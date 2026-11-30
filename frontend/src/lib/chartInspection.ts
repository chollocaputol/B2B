// Pick a recorded row, not an interpolated value. All x positions must be ordered.
export function inspectPoint(xs: readonly number[], valid: readonly boolean[], px: number, maxDistance: number): number | null {
    if (!xs.length || !Number.isFinite(px) || !Number.isFinite(maxDistance) || maxDistance < 0) return null;
    let lo = 0, hi = xs.length;
    while (lo < hi) { const m = (lo + hi) >>> 1; if (xs[m] < px) lo = m + 1; else hi = m; }
    const candidates = [lo - 1, lo].filter(i => i >= 0 && i < xs.length);
    const i = candidates.reduce((best, j) => Math.abs(xs[j] - px) < Math.abs(xs[best] - px) ? j : best, candidates[0]);
    return i !== undefined && valid[i] && Math.abs(xs[i] - px) <= maxDistance ? i : null;
}
