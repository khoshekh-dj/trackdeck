// TrackDeck's update check and active-users count, on Cloudflare Workers.
//
// GET /v1/latest           the latest TrackDeck version, as plain text
// GET /v1/latest?v=&os=    the same, and counts one check for that version
//                          and system (mac, windows or linux) for today
// GET /v1/stats            the daily counts, as JSON, for anyone to see
//
// TrackDeck's automatic update check calls /v1/latest with its version and
// system at most once a day. Nothing else is sent, and nothing else is kept:
// no IP addresses, IDs or cookies, only a count per day, version and system.

const LATEST_URL = 'https://raw.githubusercontent.com/khoshekh-dj/trackdeck/main/VERSION';
const VERSION = /^\d{1,3}\.\d{1,3}\.\d{1,3}$/;
const SYSTEMS = new Set(['mac', 'windows', 'linux']);
const STATS_DAYS = 90;

const CORS = {
  'access-control-allow-origin': '*',
  'access-control-allow-methods': 'GET, OPTIONS',
};

function text(body, status = 200, extra = {}) {
  return new Response(body, {
    status,
    headers: { 'content-type': 'text/plain; charset=utf-8', ...CORS, ...extra },
  });
}

function json(body, extra = {}) {
  return new Response(JSON.stringify(body), {
    headers: { 'content-type': 'application/json; charset=utf-8', ...CORS, ...extra },
  });
}

function day(offset = 0) {
  return new Date(Date.now() + offset * 86400000).toISOString().slice(0, 10);
}

// The version on GitHub, cached at Cloudflare for ten minutes.
async function latestVersion() {
  const r = await fetch(LATEST_URL, { cf: { cacheTtl: 600, cacheEverything: true } });
  if (!r.ok) {
    return null;
  }
  const v = (await r.text()).trim();
  return VERSION.test(v) ? v : null;
}

async function count(env, version, os) {
  await env.DB.prepare(
    'INSERT INTO daily (day, version, os, n) VALUES (?1, ?2, ?3, 1) ' +
      'ON CONFLICT (day, version, os) DO UPDATE SET n = n + 1',
  )
    .bind(day(), version, os)
    .run();
}

async function stats(env) {
  const since = day(-(STATS_DAYS - 1));
  const week = day(-6);
  const [daily, versions, systems] = await env.DB.batch([
    env.DB.prepare('SELECT day, SUM(n) AS checks FROM daily WHERE day >= ?1 GROUP BY day ORDER BY day').bind(since),
    env.DB.prepare(
      'SELECT version, SUM(n) AS checks FROM daily WHERE day >= ?1 GROUP BY version ORDER BY checks DESC',
    ).bind(week),
    env.DB.prepare('SELECT os, SUM(n) AS checks FROM daily WHERE day >= ?1 GROUP BY os ORDER BY checks DESC').bind(
      week,
    ),
  ]);
  const byDay = Object.fromEntries(daily.results.map((r) => [r.day, r.checks]));
  return {
    about:
      'Daily update checks from TrackDeck. Each copy checks at most once a day, ' +
      'so a day’s count is roughly how many copies were opened that day. ' +
      'Copies with automatic update checks turned off are not counted.',
    today: byDay[day()] ?? 0,
    yesterday: byDay[day(-1)] ?? 0,
    daily: daily.results,
    last7Days: { versions: versions.results, systems: systems.results },
  };
}

export default {
  async fetch(request, env, ctx) {
    if (request.method === 'OPTIONS') {
      return new Response(null, { headers: CORS });
    }
    if (request.method !== 'GET') {
      return text('Method not allowed\n', 405);
    }

    const url = new URL(request.url);

    if (url.pathname === '/v1/latest') {
      const v = url.searchParams.get('v') ?? '';
      const os = url.searchParams.get('os') ?? '';
      if (VERSION.test(v) && SYSTEMS.has(os)) {
        // counted after the answer is sent; a failed count never fails the check
        ctx.waitUntil(count(env, v, os).catch(() => {}));
      }
      const latest = await latestVersion();
      if (!latest) {
        return text('Unavailable\n', 502);
      }
      return text(latest + '\n', 200, { 'cache-control': 'no-store' });
    }

    if (url.pathname === '/v1/stats') {
      const cache = caches.default;
      const key = new Request(url.origin + '/v1/stats');
      const hit = await cache.match(key);
      if (hit) {
        return hit;
      }
      const response = json(await stats(env), { 'cache-control': 'public, max-age=300' });
      ctx.waitUntil(cache.put(key, response.clone()));
      return response;
    }

    return text('Not found\n', 404);
  },
};
