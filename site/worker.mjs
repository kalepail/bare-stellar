// The X post is a link only. Serve the locally generated revised demo assets.
export default {
  fetch(request, env) {
    const path = new URL(request.url).pathname;
    if (path === '/api/tweet' || path.startsWith('/contracts/published.')) {
      return new Response('Not found', { status: 404 });
    }
    return env.ASSETS.fetch(request);
  },
};
