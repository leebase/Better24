import type { IncomingMessage } from "node:http";
import net from "node:net";

export interface CidrEntry {
  readonly family: 4 | 6;
  readonly network: bigint;
  readonly maskBits: number;
}

export interface SecurityConfig {
  readonly trustProxy: boolean;
  readonly trustedProxyCidrs: readonly CidrEntry[];
  readonly allowedHosts: ReadonlySet<string> | null;
  readonly allowedOrigins: ReadonlySet<string> | null;
  readonly cspConnectSrc: string;
}

export function normalizeIp(raw: string | undefined): string {
  if (!raw) return "";
  let s = raw.trim();
  const zoneIdx = s.indexOf("%");
  if (zoneIdx !== -1) {
    s = s.slice(0, zoneIdx);
  }
  const lower = s.toLowerCase();
  if (lower.startsWith("::ffff:")) {
    const tail = lower.slice("::ffff:".length);
    if (net.isIPv4(tail)) {
      return tail;
    }
  }
  if (net.isIP(s) === 0) {
    return "";
  }
  return lower;
}

function ipv4ToBigInt(ip: string): bigint | null {
  const parts = ip.split(".");
  if (parts.length !== 4) return null;
  let val = 0n;
  for (const p of parts) {
    if (!/^(?:0|[1-9][0-9]*)$/.test(p)) return null;
    const n = Number(p);
    if (n < 0 || n > 255) return null;
    val = (val << 8n) | BigInt(n);
  }
  return val;
}

function ipv6ToBigInt(ip: string): bigint | null {
  let addr = ip.toLowerCase();
  if (addr.includes(".")) {
    const lastColon = addr.lastIndexOf(":");
    if (lastColon === -1) return null;
    const v4 = ipv4ToBigInt(addr.slice(lastColon + 1));
    if (v4 === null) return null;
    const hi = ((v4 >> 16n) & 0xffffn).toString(16);
    const lo = (v4 & 0xffffn).toString(16);
    addr = `${addr.slice(0, lastColon)}:${hi}:${lo}`;
  }
  const halves = addr.split("::");
  if (halves.length > 2) return null;
  let groups: string[];
  if (halves.length === 2) {
    const left = halves[0] ? halves[0].split(":") : [];
    const right = halves[1] ? halves[1].split(":") : [];
    const missing = 8 - (left.length + right.length);
    if (missing < 1) return null;
    groups = [...left, ...Array<string>(missing).fill("0"), ...right];
  } else {
    groups = addr.split(":");
  }
  if (groups.length !== 8) return null;
  let val = 0n;
  for (const g of groups) {
    if (!/^[0-9a-f]{1,4}$/.test(g)) return null;
    val = (val << 16n) | BigInt(Number.parseInt(g, 16));
  }
  return val;
}

export function parseCidrList(csv: string): CidrEntry[] {
  const out: CidrEntry[] = [];
  for (const raw of csv.split(",")) {
    const trimmed = raw.trim();
    if (!trimmed) continue;
    const slash = trimmed.indexOf("/");
    const ipPart = slash === -1 ? trimmed : trimmed.slice(0, slash);
    const norm = normalizeIp(ipPart);
    const fam = net.isIP(norm);
    if (fam !== 4 && fam !== 6) {
      throw new Error(`Invalid CIDR IP: ${trimmed}`);
    }
    const maxBits = fam === 4 ? 32 : 128;
    const bitsStr = slash === -1 ? String(maxBits) : trimmed.slice(slash + 1);
    if (!/^(?:0|[1-9][0-9]*)$/.test(bitsStr)) {
      throw new Error(`Invalid CIDR prefix length: ${trimmed}`);
    }
    const maskBits = Number(bitsStr);
    if (maskBits < 0 || maskBits > maxBits) {
      throw new Error(`Out-of-range CIDR prefix length: ${trimmed}`);
    }
    const rawNum = fam === 4 ? ipv4ToBigInt(norm) : ipv6ToBigInt(norm);
    if (rawNum === null) {
      throw new Error(`Failed to parse CIDR IP: ${trimmed}`);
    }
    const shift = BigInt(maxBits - maskBits);
    const fullMask = ((1n << BigInt(maxBits)) - 1n) ^ ((1n << shift) - 1n);
    out.push({
      family: fam,
      network: rawNum & fullMask,
      maskBits,
    });
  }
  return out;
}

export function ipMatchesCidrs(ip: string, cidrs: readonly CidrEntry[]): boolean {
  const norm = normalizeIp(ip);
  const fam = net.isIP(norm);
  if (fam !== 4 && fam !== 6) return false;
  const num = fam === 4 ? ipv4ToBigInt(norm) : ipv6ToBigInt(norm);
  if (num === null) return false;
  const maxBits = fam === 4 ? 32 : 128;
  for (const c of cidrs) {
    if (c.family !== fam) continue;
    const shift = BigInt(maxBits - c.maskBits);
    const mask = ((1n << BigInt(maxBits)) - 1n) ^ ((1n << shift) - 1n);
    if ((num & mask) === c.network) {
      return true;
    }
  }
  return false;
}

export function resolveClientIp(req: IncomingMessage, cfg: SecurityConfig): string {
  const remote = normalizeIp(req.socket.remoteAddress);
  if (!cfg.trustProxy) {
    return remote || "0.0.0.0";
  }
  if (!remote || !ipMatchesCidrs(remote, cfg.trustedProxyCidrs)) {
    return remote || "0.0.0.0";
  }
  const realIpHeader = req.headers["x-real-ip"];
  if (typeof realIpHeader === "string") {
    const candidate = normalizeIp(realIpHeader);
    if (candidate && net.isIP(candidate) !== 0) {
      return candidate;
    }
  }
  return remote;
}

export function validateUpgradeHeaders(
  req: IncomingMessage,
  cfg: SecurityConfig,
  boundPort: number,
): { ok: true } | { ok: false; reason: string } {
  const rawHost = req.headers.host;
  if (typeof rawHost !== "string" || rawHost.trim().length === 0) {
    return { ok: false, reason: "Missing Host header" };
  }
  const host = rawHost.trim().toLowerCase();
  if (cfg.allowedHosts !== null) {
    if (!cfg.allowedHosts.has(host)) {
      return { ok: false, reason: "Disallowed Host header" };
    }
  } else {
    const defaults = new Set([
      `127.0.0.1:${boundPort}`,
      `localhost:${boundPort}`,
      `[::1]:${boundPort}`,
    ]);
    if (!defaults.has(host)) {
      return { ok: false, reason: "Disallowed default Host header" };
    }
  }

  const rawOrigin = req.headers.origin;
  if (typeof rawOrigin !== "string" || rawOrigin.trim().length === 0) {
    return { ok: false, reason: "Missing Origin header" };
  }
  let normalizedOrigin: string;
  try {
    const u = new URL(rawOrigin);
    if (u.protocol !== "http:" && u.protocol !== "https:") {
      return { ok: false, reason: "Unsupported Origin scheme" };
    }
    normalizedOrigin = u.origin.toLowerCase();
  } catch {
    return { ok: false, reason: "Malformed Origin header" };
  }

  if (cfg.allowedOrigins !== null) {
    if (!cfg.allowedOrigins.has(normalizedOrigin)) {
      return { ok: false, reason: "Disallowed Origin header" };
    }
  } else {
    const defaults = new Set([
      `http://127.0.0.1:${boundPort}`,
      `http://localhost:${boundPort}`,
      `http://[::1]:${boundPort}`,
    ]);
    if (!defaults.has(normalizedOrigin)) {
      return { ok: false, reason: "Disallowed default Origin header" };
    }
  }

  return { ok: true };
}

interface BucketEntry {
  tokens: number;
  lastRefillNs: bigint;
}

/**
 * Bounded-memory per-IP token bucket limiter using Map insertion order as LRU.
 */
export class BoundedTokenBucketLimiter {
  private readonly maxEntries: number;
  private readonly capacity: number;
  private readonly refillPerSec: number;
  private readonly table = new Map<string, BucketEntry>();

  constructor(options: { maxEntries: number; capacity: number; refillPerSec: number }) {
    this.maxEntries = options.maxEntries;
    this.capacity = options.capacity;
    this.refillPerSec = options.refillPerSec;
  }

  consume(key: string, nowNs: bigint, cost = 1): boolean {
    let entry = this.table.get(key);
    if (entry !== undefined) {
      // Refresh LRU position
      this.table.delete(key);
      const elapsedSec = Number(nowNs - entry.lastRefillNs) / 1_000_000_000;
      if (elapsedSec > 0) {
        entry.tokens = Math.min(this.capacity, entry.tokens + elapsedSec * this.refillPerSec);
        entry.lastRefillNs = nowNs;
      }
    } else {
      if (this.table.size >= this.maxEntries) {
        const oldestKey = this.table.keys().next().value;
        if (oldestKey !== undefined) {
          this.table.delete(oldestKey);
        }
      }
      entry = { tokens: this.capacity, lastRefillNs: nowNs };
    }
    this.table.set(key, entry);

    if (entry.tokens < cost) {
      return false;
    }
    entry.tokens -= cost;
    return true;
  }

  size(): number {
    return this.table.size;
  }
}

export function buildSecurityHeaders(cspConnectSrc: string): Record<string, string> {
  return {
    "Content-Security-Policy": [
      "default-src 'self'",
      "img-src 'self' data:",
      "style-src 'self'",
      "script-src 'self'",
      `connect-src ${cspConnectSrc}`,
      "object-src 'none'",
      "base-uri 'self'",
      "frame-ancestors 'none'",
      "form-action 'self'",
    ].join("; "),
    "X-Content-Type-Options": "nosniff",
    "X-Frame-Options": "DENY",
    "Referrer-Policy": "no-referrer",
    "Permissions-Policy": "camera=(), microphone=(), geolocation=()",
  };
}
