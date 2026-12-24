// The X post is a link only. Serve the locally generated token demo assets.
export default {
  fetch(request, env) {
    const path = new URL(request.url).pathname;
    if (path === '/api/tweet' || path.startsWith('/contracts/published.') || path.startsWith('/contracts/revised.')) {
      return new Response('Not found', { status: 404 });
    }
    return env.ASSETS.fetch(request);
  },
};
