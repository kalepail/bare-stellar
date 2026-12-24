for (const b of document.querySelectorAll('[data-copy]')) {
  b.onclick = async () => {
    try { await navigator.clipboard.writeText(document.getElementById(b.dataset.copy).textContent); b.textContent = 'Copied'; } catch { b.textContent = 'Can’t copy here'; }
    setTimeout(() => { b.textContent = 'Copy'; }, 2000);
  };
}
