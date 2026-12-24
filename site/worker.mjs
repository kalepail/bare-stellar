// Cloudflare Worker for tweet-token.stellar.buzz
// Serves static assets from env.ASSETS and exposes GET /api/tweet to pull the live X post.

const TWEET_ID = '2136113908167365118';
const TWEET_HANDLE = 'kalepail';
const TWEET_URL = `https://x.com/${TWEET_HANDLE}/status/${TWEET_ID}`;

function decodeHtmlEntities(str) {
  return str
    .replace(/&#x([0-9a-fA-F]+);/g, (_, hex) => String.fromCodePoint(parseInt(hex, 16)))
    .replace(/&#([0-9]+);/g, (_, dec) => String.fromCodePoint(parseInt(dec, 10)))
    .replace(/&amp;/g, '&')
    .replace(/&lt;/g, '<')
    .replace(/&gt;/g, '>')
    .replace(/&quot;/g, '"')
    .replace(/&#39;/g, "'");
}

function sliceDisplayText(raw) {
  const full = String(raw?.text || '');
  const range = raw?.display_text_range;
  if (Array.isArray(range) && range.length === 2) {
    return Array.from(full).slice(range[0], range[1]).join('').trim();
  }
  return full.trim();
}

async function fetchFromOembed(fresh) {
  const endpoint = `https://publish.twitter.com/oembed?url=${encodeURIComponent(TWEET_URL)}&omit_script=true`;
  const resp = await fetch(endpoint, {
    headers: { 'user-agent': 'bare-stellar-tweet-token/1.0' },
    cf: fresh ? { cacheTtl: 0 } : { cacheTtl: 300, cacheEverything: true },
  });
  if (!resp.ok) throw new Error(`X oEmbed HTTP ${resp.status}`);
  const data = await resp.json();
  const match = String(data.html || '').match(/<p[^>]*>([\s\S]*?)<\/p>/);
  if (!match) throw new Error('X oEmbed missing tweet paragraph');
  const text = decodeHtmlEntities(match[1].replace(/<br\s*\/?>/gi, '\n').replace(/<[^>]+>/g, '')).trim();
  const dateMatch = String(data.html || '').match(new RegExp(`<a [^>]*status/${TWEET_ID}[^>]*>([^<]+)</a>`));
  return {
    ok: true,
    source: 'X oEmbed',
    sourceUrl: 'https://publish.twitter.com/oembed',
    url: TWEET_URL,
    id: TWEET_ID,
    authorName: data.author_name || 'Tyler van der Hoeven',
    authorHandle: `@${TWEET_HANDLE}`,
    postedAt: dateMatch ? dateMatch[1] : 'December 24, 2026',
    fetchedAt: new Date().toISOString(),
    text,
  };
}

async function fetchFromFxTwitter(fresh) {
  const endpoint = `https://api.fxtwitter.com/${TWEET_HANDLE}/status/${TWEET_ID}`;
  const resp = await fetch(endpoint, {
    headers: { 'user-agent': 'bare-stellar-tweet-token/1.0' },
    cf: fresh ? { cacheTtl: 0 } : { cacheTtl: 300, cacheEverything: true },
  });
  if (!resp.ok) throw new Error(`FxTwitter HTTP ${resp.status}`);
  const data = await resp.json();
  const text = sliceDisplayText(data?.tweet?.raw_text) || String(data?.tweet?.text || '').trim();
  if (!text) throw new Error('FxTwitter missing tweet text');
  return {
    ok: true,
    source: 'FxTwitter mirror',
    sourceUrl: endpoint,
    url: TWEET_URL,
    id: TWEET_ID,
    authorName: data?.tweet?.author?.name || 'Tyler van der Hoeven',
    authorHandle: `@${data?.tweet?.author?.screen_name || TWEET_HANDLE}`,
    postedAt: 'December 24, 2026',
    fetchedAt: new Date().toISOString(),
    text,
  };
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (request.method === 'GET' && url.pathname === '/api/tweet') {
      const fresh = url.searchParams.has('fresh');
      const headers = {
        'content-type': 'application/json; charset=utf-8',
        'cache-control': fresh ? 'no-store' : 'public, max-age=60',
      };
      try {
        const payload = await fetchFromOembed(fresh);
        return new Response(JSON.stringify(payload), { status: 200, headers });
      } catch (primaryErr) {
        try {
          const payload = await fetchFromFxTwitter(fresh);
          return new Response(JSON.stringify(payload), { status: 200, headers });
        } catch (fallbackErr) {
          return new Response(
            JSON.stringify({
              ok: false,
              url: TWEET_URL,
              error: `${primaryErr.message}; ${fallbackErr.message}`,
            }),
            { status: 502, headers: { 'content-type': 'application/json; charset=utf-8', 'cache-control': 'no-store' } }
          );
        }
      }
    }
    return env.ASSETS.fetch(request);
  },
};
