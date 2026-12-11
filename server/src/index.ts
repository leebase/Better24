import path from "node:path";
import { fileURLToPath } from "node:url";
import { createBetter24Server } from "./server.ts";

function parseCsvEnv(val: string | undefined): readonly string[] | null {
  if (val === undefined || val.trim() === "") return null;
  return val
    .split(",")
    .map((s) => s.trim())
    .filter(Boolean);
}

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, "..", "..");

const host = process.env["HOST"] ?? "127.0.0.1";
const port = Number.parseInt(process.env["PORT"] ?? "8024", 10);
const webDistDir = process.env["WEB_DIST_DIR"] ?? path.join(repoRoot, "web", "dist");
const trustProxy = process.env["TRUST_PROXY"] === "1";
const trustedProxyCidr = process.env["TRUSTED_PROXY_CIDR"] ?? "127.0.0.1/32,::1/128";
const allowedHosts = parseCsvEnv(process.env["ALLOWED_HOSTS"]);
const allowedOrigins = parseCsvEnv(process.env["ALLOWED_ORIGINS"]);
const cspConnectSrc = process.env["CSP_CONNECT_SRC"] ?? "'self' ws: wss:";

const srv = createBetter24Server({
  host,
  port: Number.isFinite(port) ? port : 8024,
  webDistDir,
  trustProxy,
  trustedProxyCidr,
  allowedHosts,
  allowedOrigins,
  cspConnectSrc,
});

const bound = await srv.start();
console.log(
  JSON.stringify({
    event: "server_started",
    host: bound.host,
    port: bound.port,
    trustProxy,
    webDistDir,
  }),
);

async function shutdown(signal: string): Promise<void> {
  console.log(JSON.stringify({ event: "server_stopping", signal }));
  await srv.close();
  process.exit(0);
}

process.on("SIGINT", () => void shutdown("SIGINT"));
process.on("SIGTERM", () => void shutdown("SIGTERM"));
