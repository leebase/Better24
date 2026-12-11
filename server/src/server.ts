import fs from "node:fs";
import http, { type IncomingMessage, type ServerResponse } from "node:http";
import type { Duplex } from "node:stream";
import path from "node:path";
import { WebSocketServer, type WebSocket } from "ws";
import { ensureClassicPrecomputed } from "./proof.ts";
import { DEFAULT_ROOM_TUNING, RoomManager, type RoomTuning } from "./room.ts";
import {
  BoundedTokenBucketLimiter,
  type SecurityConfig,
  buildSecurityHeaders,
  parseCidrList,
  resolveClientIp,
  validateUpgradeHeaders,
} from "./security.ts";

export interface ServerOptions {
  readonly host?: string;
  readonly port?: number;
  readonly webDistDir?: string;
  readonly trustProxy?: boolean;
  readonly trustedProxyCidr?: string;
  readonly allowedHosts?: readonly string[] | null;
  readonly allowedOrigins?: readonly string[] | null;
  readonly cspConnectSrc?: string;
  readonly maxConnections?: number;
  readonly maxPreJoinSockets?: number;
  readonly preJoinTimeoutMs?: number;
  readonly roomCreateCapacity?: number;
  readonly roomCreateRefillPerSec?: number;
  readonly msgBurstCapacity?: number;
  readonly msgBurstRefillPerSec?: number;
  readonly heartbeatIntervalMs?: number;
  readonly roomTuning?: Partial<RoomTuning>;
}

interface SocketSession {
  readonly clientIp: string;
  isAlive: boolean;
  joined: boolean;
  roomCode: string | null;
  seatId: string | null;
  preJoinTimer: NodeJS.Timeout | null;
}

const MIME_TYPES: Record<string, string> = {
  ".html": "text/html; charset=utf-8",
  ".js": "application/javascript; charset=utf-8",
  ".css": "text/css; charset=utf-8",
  ".json": "application/json; charset=utf-8",
  ".webmanifest": "application/manifest+json; charset=utf-8",
  ".png": "image/png",
  ".jpg": "image/jpeg",
  ".jpeg": "image/jpeg",
  ".svg": "image/svg+xml",
  ".ico": "image/x-icon",
};

function sendErrorWs(ws: WebSocket, code: string, message: string, cmdId?: string): void {
  if (ws.readyState !== 1) return;
  try {
    ws.send(JSON.stringify({ v: 1, type: "error", code, message, ...(cmdId ? { cmdId } : {}) }));
  } catch {
    // Ignore send errors.
  }
}

export function createBetter24Server(opts: ServerOptions = {}) {
  ensureClassicPrecomputed();

  const host = opts.host ?? "127.0.0.1";
  const port = opts.port ?? 8024;
  const maxConnections = opts.maxConnections ?? 200;
  const maxPreJoinSockets = opts.maxPreJoinSockets ?? 50;
  const preJoinTimeoutMs = opts.preJoinTimeoutMs ?? 10_000;

  const webDistRealDir =
    opts.webDistDir && fs.existsSync(opts.webDistDir) ? fs.realpathSync(opts.webDistDir) : null;

  const securityCfg: SecurityConfig = {
    trustProxy: opts.trustProxy ?? false,
    trustedProxyCidrs: parseCidrList(opts.trustedProxyCidr ?? "127.0.0.1/32,::1/128"),
    allowedHosts:
      opts.allowedHosts !== undefined
        ? opts.allowedHosts === null
          ? null
          : new Set(opts.allowedHosts.map((h) => h.trim().toLowerCase()).filter(Boolean))
        : null,
    allowedOrigins:
      opts.allowedOrigins !== undefined
        ? opts.allowedOrigins === null
          ? null
          : new Set(opts.allowedOrigins.map((o) => o.trim().toLowerCase()).filter(Boolean))
        : null,
    cspConnectSrc: opts.cspConnectSrc ?? "'self' ws: wss:",
  };

  const securityHeaders = buildSecurityHeaders(securityCfg.cspConnectSrc);
  const roomManager = new RoomManager(opts.roomTuning);

  const roomCreateLimiter = new BoundedTokenBucketLimiter({
    maxEntries: 10_000,
    capacity: opts.roomCreateCapacity ?? 5,
    refillPerSec: opts.roomCreateRefillPerSec ?? 1 / 12,
  });
  const msgBurstLimiter = new BoundedTokenBucketLimiter({
    maxEntries: 10_000,
    capacity: opts.msgBurstCapacity ?? 60,
    refillPerSec: opts.msgBurstRefillPerSec ?? 20,
  });

  const allSockets = new Set<WebSocket>();
  const socketSessions = new Map<WebSocket, SocketSession>();
  const preJoinSockets = new Set<WebSocket>();
  let boundPort = port;

  const wss = new WebSocketServer({
    noServer: true,
    perMessageDeflate: false,
    maxPayload: 4096,
  });

  function writeHttpHeaders(res: ServerResponse, extra: Record<string, string> = {}): void {
    for (const [k, v] of Object.entries(securityHeaders)) {
      res.setHeader(k, v);
    }
    for (const [k, v] of Object.entries(extra)) {
      res.setHeader(k, v);
    }
  }

  function handleHttpRequest(req: IncomingMessage, res: ServerResponse): void {
    const method = (req.method ?? "GET").toUpperCase();
    if (method !== "GET" && method !== "HEAD") {
      writeHttpHeaders(res, { "Content-Type": "application/json; charset=utf-8", "Cache-Control": "no-store" });
      res.statusCode = 405;
      res.end(JSON.stringify({ ok: false, error: "METHOD_NOT_ALLOWED" }));
      return;
    }

    let pathname: string;
    try {
      const parsedUrl = new URL(req.url ?? "/", "http://localhost");
      pathname = decodeURIComponent(parsedUrl.pathname);
    } catch {
      writeHttpHeaders(res, { "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store" });
      res.statusCode = 400;
      res.end("Bad Request");
      return;
    }

    if (pathname === "/healthz") {
      writeHttpHeaders(res, {
        "Content-Type": "application/json; charset=utf-8",
        "Cache-Control": "no-store",
      });
      res.statusCode = 200;
      const body = JSON.stringify({
        ok: true,
        rooms: roomManager.rooms.size,
        connections: allSockets.size,
      });
      res.end(method === "HEAD" ? undefined : body);
      return;
    }

    if (pathname === "/ws") {
      writeHttpHeaders(res, { "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store" });
      res.statusCode = 426;
      res.end("Upgrade Required");
      return;
    }

    if (!webDistRealDir) {
      writeHttpHeaders(res, { "Content-Type": "text/plain; charset=utf-8", "Cache-Control": "no-store" });
      res.statusCode = 404;
      res.end("Not Found");
      return;
    }

    if (pathname.includes("\0")) {
      writeHttpHeaders(res, { "Content-Type": "text/plain; charset=utf-8" });
      res.statusCode = 400;
      res.end("Bad Request");
      return;
    }

    const relPath = pathname === "/" ? "index.html" : pathname.replace(/^\/+/, "");
    const candidate = path.resolve(webDistRealDir, relPath);
    if (!candidate.startsWith(webDistRealDir + path.sep) && candidate !== webDistRealDir) {
      writeHttpHeaders(res, { "Content-Type": "text/plain; charset=utf-8" });
      res.statusCode = 403;
      res.end("Forbidden");
      return;
    }

    let targetFile = candidate;
    if (!fs.existsSync(targetFile) || fs.statSync(targetFile).isDirectory()) {
      // SPA fallback only for extensionless client routes
      if (path.extname(relPath) === "") {
        targetFile = path.join(webDistRealDir, "index.html");
      } else {
        writeHttpHeaders(res, { "Content-Type": "text/plain; charset=utf-8" });
        res.statusCode = 404;
        res.end("Not Found");
        return;
      }
    }

    let realFile: string;
    try {
      realFile = fs.realpathSync(targetFile);
    } catch {
      writeHttpHeaders(res, { "Content-Type": "text/plain; charset=utf-8" });
      res.statusCode = 404;
      res.end("Not Found");
      return;
    }

    if (!realFile.startsWith(webDistRealDir + path.sep)) {
      writeHttpHeaders(res, { "Content-Type": "text/plain; charset=utf-8" });
      res.statusCode = 403;
      res.end("Forbidden");
      return;
    }

    const ext = path.extname(realFile).toLowerCase();
    const contentType = MIME_TYPES[ext] ?? "application/octet-stream";
    const isVolatile =
      relPath === "index.html" ||
      relPath === "sw.js" ||
      relPath === "manifest.webmanifest" ||
      relPath === "assets/decks/manifest.json";
    const cacheControl = isVolatile
      ? "no-cache"
      : ext === ".js" || ext === ".css"
        ? "public, max-age=31536000, immutable"
        : "public, max-age=86400";

    if (method === "HEAD") {
      fs.access(realFile, fs.constants.R_OK, (err) => {
        if (err) {
          writeHttpHeaders(res, {
            "Content-Type": "text/plain; charset=utf-8",
            "Cache-Control": "no-store",
          });
          res.statusCode = 500;
          res.end();
          return;
        }
        writeHttpHeaders(res, {
          "Content-Type": contentType,
          "Cache-Control": cacheControl,
        });
        res.statusCode = 200;
        res.end();
      });
      return;
    }

    const stream = fs.createReadStream(realFile);
    stream.on("error", () => {
      if (!res.headersSent) {
        writeHttpHeaders(res, {
          "Content-Type": "text/plain; charset=utf-8",
          "Cache-Control": "no-store",
        });
        res.statusCode = 500;
        res.end("Internal Server Error");
      } else {
        res.destroy();
      }
    });
    res.on("close", () => {
      stream.destroy();
    });
    stream.on("open", () => {
      writeHttpHeaders(res, {
        "Content-Type": contentType,
        "Cache-Control": cacheControl,
      });
      res.statusCode = 200;
      stream.pipe(res);
    });
  }

  const httpServer = http.createServer({ maxHeaderSize: 8192 }, handleHttpRequest);
  httpServer.headersTimeout = 10_000;
  httpServer.requestTimeout = 15_000;

  function rejectUpgrade(socket: Duplex, statusCode: number, reason: string): void {
    socket.write(
      `HTTP/1.1 ${statusCode} ${reason}\r\nConnection: close\r\nContent-Type: text/plain\r\nContent-Length: ${Buffer.byteLength(reason)}\r\n\r\n${reason}`,
    );
    socket.destroy();
  }

  httpServer.on("upgrade", (req, socket, head) => {
    let pathname: string;
    try {
      pathname = new URL(req.url ?? "/", "http://localhost").pathname;
    } catch {
      return rejectUpgrade(socket, 400, "Bad Request");
    }
    if (pathname !== "/ws") {
      return rejectUpgrade(socket, 404, "Not Found");
    }

    const headerCheck = validateUpgradeHeaders(req, securityCfg, boundPort);
    if (!headerCheck.ok) {
      return rejectUpgrade(socket, 403, "Forbidden");
    }

    if (allSockets.size >= maxConnections || preJoinSockets.size >= maxPreJoinSockets) {
      return rejectUpgrade(socket, 503, "Service Unavailable");
    }

    const clientIp = resolveClientIp(req, securityCfg);

    wss.handleUpgrade(req, socket, head, (ws) => {
      allSockets.add(ws);
      preJoinSockets.add(ws);

      const session: SocketSession = {
        clientIp,
        isAlive: true,
        joined: false,
        roomCode: null,
        seatId: null,
        preJoinTimer: null,
      };
      socketSessions.set(ws, session);

      ws.on("pong", () => {
        session.isAlive = true;
      });

      session.preJoinTimer = setTimeout(() => {
        if (!session.joined && ws.readyState === 1) {
          sendErrorWs(ws, "PREJOIN_TIMEOUT", "Must create or join a room within timeout");
          ws.close(4002, "Pre-join timeout");
        }
      }, preJoinTimeoutMs);
      session.preJoinTimer.unref?.();

      ws.on("message", (data, isBinary) => {
        if (isBinary) {
          sendErrorWs(ws, "INVALID_FRAME", "Binary frames are not supported");
          ws.close(1003, "Unsupported frame type");
          return;
        }
        const nowNs = process.hrtime.bigint();
        if (!msgBurstLimiter.consume(session.clientIp, nowNs, 1)) {
          sendErrorWs(ws, "RATE_LIMITED", "Message rate limit exceeded");
          return;
        }

        let msg: unknown;
        try {
          msg = JSON.parse(data.toString("utf8"));
        } catch {
          sendErrorWs(ws, "MALFORMED_JSON", "Invalid JSON payload");
          return;
        }
        if (typeof msg !== "object" || msg === null || Array.isArray(msg)) {
          sendErrorWs(ws, "INVALID_MESSAGE", "Message must be a JSON object");
          return;
        }
        const obj = msg as Record<string, unknown>;
        const cmdId = typeof obj["cmdId"] === "string" && obj["cmdId"].length <= 64 ? obj["cmdId"] : undefined;
        if (obj["v"] !== 1 || typeof obj["type"] !== "string") {
          sendErrorWs(ws, "UNSUPPORTED_PROTOCOL", "Expected protocol v:1 and string type", cmdId);
          return;
        }

        if (!session.joined) {
          const typ = obj["type"];
          if (typ === "ping") {
            if (ws.readyState === 1) {
              ws.send(JSON.stringify({ v: 1, type: "pong" }));
            }
            return;
          }

          if (typ === "create_room") {
            if (!roomCreateLimiter.consume(session.clientIp, nowNs, 1)) {
              sendErrorWs(ws, "RATE_LIMITED", "Room creation rate limit exceeded", cmdId);
              return;
            }
            const created = roomManager.createRoom(obj["config"], nowNs, session.clientIp);
            if (!created.ok) {
              sendErrorWs(ws, created.code, created.message, cmdId);
              return;
            }
            const added = created.room.addSeat(ws, obj["nickname"], nowNs, true);
            if (!added.ok) {
              created.room.destroy(4000, added.message);
              roomManager.rooms.delete(created.room.roomCode);
              sendErrorWs(ws, added.code, added.message, cmdId);
              return;
            }
            session.joined = true;
            session.roomCode = created.room.roomCode;
            session.seatId = added.seatId;
            preJoinSockets.delete(ws);
            if (session.preJoinTimer) {
              clearTimeout(session.preJoinTimer);
              session.preJoinTimer = null;
            }
            return;
          }

          if (typ === "join_room") {
            const roomCode = typeof obj["roomCode"] === "string" ? obj["roomCode"] : "";
            const inviteSecret = typeof obj["inviteSecret"] === "string" ? obj["inviteSecret"] : "";
            const room = roomManager.getRoom(roomCode);
            if (!room || !room.verifyInviteSecret(inviteSecret)) {
              sendErrorWs(ws, "INVALID_ROOM_OR_SECRET", "Invalid room code or invite secret", cmdId);
              return;
            }
            const added = room.addSeat(ws, obj["nickname"], nowNs, true);
            if (!added.ok) {
              sendErrorWs(ws, added.code, added.message, cmdId);
              return;
            }
            session.joined = true;
            session.roomCode = room.roomCode;
            session.seatId = added.seatId;
            preJoinSockets.delete(ws);
            if (session.preJoinTimer) {
              clearTimeout(session.preJoinTimer);
              session.preJoinTimer = null;
            }
            return;
          }

          if (typ === "resume_seat") {
            const roomCode = typeof obj["roomCode"] === "string" ? obj["roomCode"] : "";
            const roomInstanceId = typeof obj["roomInstanceId"] === "string" ? obj["roomInstanceId"] : "";
            const seatId = typeof obj["seatId"] === "string" ? obj["seatId"] : "";
            const resumeToken = typeof obj["resumeToken"] === "string" ? obj["resumeToken"] : "";
            const room = roomManager.getRoom(roomCode);
            if (!room) {
              sendErrorWs(ws, "UNKNOWN_ROOM", "Room not found", cmdId);
              return;
            }
            const resumed = room.resumeSeat(ws, { roomInstanceId, seatId, resumeToken }, nowNs);
            if (!resumed.ok) {
              sendErrorWs(ws, resumed.code, resumed.message, cmdId);
              return;
            }
            session.joined = true;
            session.roomCode = room.roomCode;
            session.seatId = resumed.seatId;
            preJoinSockets.delete(ws);
            if (session.preJoinTimer) {
              clearTimeout(session.preJoinTimer);
              session.preJoinTimer = null;
            }
            return;
          }

          sendErrorWs(ws, "NOT_JOINED", "Must create_room, join_room, or resume_seat first", cmdId);
          return;
        }

        const room = session.roomCode ? roomManager.getRoom(session.roomCode) : undefined;
        if (!room || !session.seatId) {
          sendErrorWs(ws, "ROOM_CLOSED", "Room no longer exists", cmdId);
          ws.close(4008, "Room closed");
          return;
        }
        room.handleCommand(session.seatId, ws, obj, nowNs);
      });

      ws.on("close", () => {
        allSockets.delete(ws);
        socketSessions.delete(ws);
        preJoinSockets.delete(ws);
        if (session.preJoinTimer) {
          clearTimeout(session.preJoinTimer);
          session.preJoinTimer = null;
        }
        if (session.joined && session.roomCode && session.seatId) {
          const room = roomManager.getRoom(session.roomCode);
          if (room) {
            room.handleDisconnect(session.seatId, ws, process.hrtime.bigint());
          }
        }
      });

      ws.on("error", () => {
        // Handled cleanly on subsequent close event.
      });
    });
  });

  const minRoomTimeoutMs = Math.min(
    opts.roomTuning?.idleRoomTimeoutMs ?? DEFAULT_ROOM_TUNING.idleRoomTimeoutMs,
    opts.roomTuning?.emptyRoomIdleMs ?? DEFAULT_ROOM_TUNING.emptyRoomIdleMs,
  );
  const idleIntervalMs = Math.min(10_000, Math.max(25, Math.floor(minRoomTimeoutMs / 2)));
  const idleSweepTimer = setInterval(() => {
    roomManager.evictIdleRooms(process.hrtime.bigint());
  }, idleIntervalMs);
  idleSweepTimer.unref?.();

  const heartbeatIntervalMs = opts.heartbeatIntervalMs ?? 25_000;
  const heartbeatTimer = setInterval(() => {
    for (const [ws, session] of socketSessions) {
      if (!session.isAlive) {
        try {
          ws.terminate();
        } catch {
          // Ignore termination errors.
        }
        continue;
      }
      session.isAlive = false;
      if (ws.readyState === 1) {
        try {
          ws.ping();
        } catch {
          try {
            ws.terminate();
          } catch {
            // Ignore.
          }
        }
      }
    }
  }, heartbeatIntervalMs);
  heartbeatTimer.unref?.();

  return {
    httpServer,
    wss,
    roomManager,
    securityConfig: securityCfg,
    async start(): Promise<{ host: string; port: number }> {
      await new Promise<void>((resolve, reject) => {
        httpServer.once("error", reject);
        httpServer.listen(port, host, () => {
          httpServer.off("error", reject);
          const addr = httpServer.address();
          if (addr && typeof addr === "object") {
            boundPort = addr.port;
          }
          resolve();
        });
      });
      return { host, port: boundPort };
    },
    async close(): Promise<void> {
      clearInterval(idleSweepTimer);
      clearInterval(heartbeatTimer);
      roomManager.destroyAll();
      for (const ws of allSockets) {
        try {
          ws.terminate();
        } catch {
          // Ignore.
        }
      }
      allSockets.clear();
      socketSessions.clear();
      preJoinSockets.clear();
      await new Promise<void>((resolve) => {
        wss.close(() => {
          httpServer.close(() => resolve());
          httpServer.closeAllConnections?.();
        });
      });
    },
    getBoundPort(): number {
      return boundPort;
    },
    getConnectionCounts(): { total: number; preJoin: number } {
      return { total: allSockets.size, preJoin: preJoinSockets.size };
    },
  };
}
