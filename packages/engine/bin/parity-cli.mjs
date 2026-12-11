import fs from "node:fs";
import {
  EngineError,
  SplitMix64,
  applyStep,
  canonicalizeAst,
  createReducerState,
  dealClassicDeck,
  dealPlayingCardDeck,
  evalRationalOp,
  formatAst,
  getAllClassic495Analyses,
  getHint,
  parseNormalizedExpr,
  parseRationalStrings,
  parseU64Seed,
  resetReducerState,
  serializeBotDecision,
  serializeClassicDealResult,
  serializeError,
  serializeHandAnalysis,
  serializeHint,
  serializePlayingCardDealResult,
  serializeRational,
  serializeReducerState,
  serializeTelemetrySummary,
  serializeVerifyResult,
  simulateBotDecision,
  solveHand,
  summarizeTelemetry,
  undoStep,
  verifyExpression,
} from "../src/index.ts";

function handleError(err) {
  if (err instanceof EngineError) {
    return serializeError(err.code);
  }
  throw err;
}

function executeCommand(cmdObj) {
  const cmd = cmdObj.cmd;
  try {
    switch (cmd) {
      case "rational_op": {
        const a = parseRationalStrings(cmdObj.a.num, cmdObj.a.den);
        const b = parseRationalStrings(cmdObj.b.num, cmdObj.b.den);
        const res = evalRationalOp(a, cmdObj.op, b);
        return `{"ok":true,"result":${serializeRational(res)}}`;
      }
      case "rational_norm": {
        const res = parseRationalStrings(cmdObj.num, cmdObj.den);
        return `{"ok":true,"result":${serializeRational(res)}}`;
      }
      case "canonical_ast": {
        const ast = parseNormalizedExpr(cmdObj.expr);
        const canon = canonicalizeAst(ast);
        const normExpr = formatAst(ast);
        return (
          `{"ok":true,` +
          `"value":${serializeRational(canon.value)},` +
          `"canonicalKey":${JSON.stringify(canon.canonicalKey)},` +
          `"normalizedExpr":${JSON.stringify(normExpr)}}`
        );
      }
      case "solve_hand": {
        const analysis = solveHand(cmdObj.hand);
        if (cmdObj.withHints) {
          const h1 = serializeHint(getHint(analysis, 1));
          const h2 = serializeHint(getHint(analysis, 2));
          const h3 = serializeHint(getHint(analysis, 3));
          return `{"ok":true,"analysis":${serializeHandAnalysis(analysis)},"hints":[${h1},${h2},${h3}]}`;
        }
        return `{"ok":true,"analysis":${serializeHandAnalysis(analysis)}}`;
      }
      case "solve_all_495": {
        const analyses = getAllClassic495Analyses();
        const items = analyses.map((a) => {
          if (cmdObj.withHints) {
            const h1 = serializeHint(getHint(a, 1));
            const h2 = serializeHint(getHint(a, 2));
            const h3 = serializeHint(getHint(a, 3));
            return `{"analysis":${serializeHandAnalysis(a)},"hints":[${h1},${h2},${h3}]}`;
          }
          return serializeHandAnalysis(a);
        });
        return `{"ok":true,"count":${analyses.length},"items":[${items.join(",")}]}`;
      }
      case "deal_classic": {
        const seed = parseU64Seed(cmdObj.seed);
        const limit = cmdObj.limit === null || cmdObj.limit === undefined ? undefined : cmdObj.limit;
        const res = dealClassicDeck(seed, cmdObj.difficultyFilter, limit);
        return `{"ok":true,"result":${serializeClassicDealResult(res)}}`;
      }
      case "deal_playing_cards": {
        const seed = parseU64Seed(cmdObj.seed);
        const limit = cmdObj.limit === null || cmdObj.limit === undefined ? undefined : cmdObj.limit;
        const res = dealPlayingCardDeck(
          cmdObj.deckType,
          seed,
          cmdObj.guaranteedSolvable,
          limit,
        );
        return `{"ok":true,"result":${serializePlayingCardDealResult(res)}}`;
      }
      case "reducer_sequence": {
        let state = createReducerState(cmdObj.hand);
        const outcomes = [`{"ok":true,"state":${serializeReducerState(state)}}`];
        for (const action of cmdObj.actions) {
          try {
            if (action.type === "step") {
              state = applyStep(state, action.left, action.op, action.right);
            } else if (action.type === "undo") {
              state = undoStep(state);
            } else if (action.type === "reset") {
              state = resetReducerState(state);
            } else {
              throw new EngineError("INVALID_ARGUMENT", "Unknown reducer action");
            }
            outcomes.push(`{"ok":true,"state":${serializeReducerState(state)}}`);
          } catch (err) {
            if (err instanceof EngineError) {
              outcomes.push(
                `{"ok":false,"error":${JSON.stringify(err.code)},"state":${serializeReducerState(state)}}`,
              );
            } else {
              throw err;
            }
          }
        }
        return `{"ok":true,"steps":[${outcomes.join(",")}]}`;
      }
      case "verify_expr": {
        const res = verifyExpression(cmdObj.hand, cmdObj.input);
        return serializeVerifyResult(res);
      }
      case "splitmix_draws": {
        const seed = parseU64Seed(cmdObj.seed);
        const rng = new SplitMix64(seed);
        const draws = [];
        for (let i = 0; i < cmdObj.count; i++) {
          draws.push(JSON.stringify(rng.nextU64().toString()));
        }
        return `{"ok":true,"draws":[${draws.join(",")}]}`;
      }
      case "splitmix_next_below": {
        const seed = parseU64Seed(cmdObj.seed);
        const rng = new SplitMix64(seed);
        const values = [];
        for (const boundStr of cmdObj.bounds) {
          if (typeof boundStr !== "string" || !/^(?:0|[1-9][0-9]*)$/.test(boundStr)) {
            return serializeError("INVALID_ARGUMENT");
          }
          const bound = BigInt(boundStr);
          values.push(JSON.stringify(rng.nextBelow(bound).toString()));
        }
        return `{"ok":true,"values":[${values.join(",")}]}`;
      }
      case "bot_decision": {
        const seed = parseU64Seed(cmdObj.seed);
        const decision = simulateBotDecision(seed, cmdObj.hand, cmdObj.skillLevel);
        return `{"ok":true,"decision":${serializeBotDecision(decision)}}`;
      }
      case "telemetry_summarize": {
        const summary = summarizeTelemetry(cmdObj.records);
        return `{"ok":true,"summary":${serializeTelemetrySummary(summary)}}`;
      }
      default:
        return serializeError("INVALID_ARGUMENT");
    }
  } catch (err) {
    return handleError(err);
  }
}

const inputPath = process.argv[2];
const raw = inputPath ? fs.readFileSync(inputPath, "utf8") : fs.readFileSync(0, "utf8");
const lines = raw.split(/\r?\n/).filter((line) => line.trim().length > 0);
const outLines = [];
for (const line of lines) {
  const cmdObj = JSON.parse(line);
  outLines.push(executeCommand(cmdObj));
}
process.stdout.write(outLines.join("\n") + "\n");
