const timers = new WeakMap();
let lastMessage = '';

function report(button, ok) {
  const tip = button.nextElementSibling;
  if (!tip) return;
  clearTimeout(timers.get(button));
  button.removeAttribute('data-copied');
  button.removeAttribute('data-failed');

  let message = ok ? 'Copied' : 'Copy failed';
  if (message === lastMessage) message += '\u00A0';
  lastMessage = message;

  tip.textContent = '';
  void button.offsetWidth;
  button.setAttribute(ok ? 'data-copied' : 'data-failed', '');
  requestAnimationFrame(() => {
    tip.textContent = message;
  });

  timers.set(
    button,
    setTimeout(() => {
      button.removeAttribute('data-copied');
      button.removeAttribute('data-failed');
      tip.textContent = '';
    }, 2000)
  );
}

async function copy(button, target) {
  const text = target.matches('input, textarea')
    ? target.value
    : target.innerText.trim();
  if (!text) return;
  try {
    await navigator.clipboard.writeText(text);
    report(button, true);
  } catch {
    report(button, false);
  }
}

if ('CommandEvent' in window) {
  document.addEventListener(
    'command',
    (event) => {
      if (event.command === '--copy' && event.target) {
        copy(event.source, event.target);
      }
    },
    true
  );
} else {
  document.addEventListener('click', (event) => {
    if (event.defaultPrevented) return;
    const button = event.target.closest('button[command="--copy"]');
    if (!button) return;
    const target = document.getElementById(button.getAttribute('commandfor'));
    if (target) copy(button, target);
  });
}

// Responsive site navigation: native Popover when narrow, inline row when it fits.
if (!Object.hasOwn(HTMLElement.prototype, 'popover')) {
  import('https://unpkg.com/@oddbird/popover-polyfill@latest/dist/popover.min.js');
}

const header = document.querySelector('.site-header');
const headerInner = header?.querySelector('.header-inner');
const menu = document.getElementById('site-menu');

if (header && headerInner && menu) {
  let isWide = false;
  let lastHeaderWidth = 0;
  let measureRaf = 0;

  const isPopoverOpen = () => {
    try {
      return menu.matches(':popover-open');
    } catch {
      return false;
    }
  };

  const syncNavbar = (force = false) => {
    const currentWidth = header.getBoundingClientRect().width;
    if (!force && !isWide && currentWidth <= lastHeaderWidth) {
      return;
    }
    lastHeaderWidth = currentWidth;

    const wasOpen = !isWide && isPopoverOpen();

    header.classList.add('is-measuring', 'is-wide');
    menu.removeAttribute('popover');
    const fitsInline = headerInner.scrollWidth <= headerInner.clientWidth;

    if (fitsInline) {
      isWide = true;
    } else {
      isWide = false;
      header.classList.remove('is-wide');
      menu.setAttribute('popover', 'auto');
      if (wasOpen && typeof menu.showPopover === 'function') {
        try {
          menu.showPopover();
        } catch {
          // Ignore if popover API is unavailable or element is not connected.
        }
      }
    }

    cancelAnimationFrame(measureRaf);
    measureRaf = requestAnimationFrame(() => {
      header.classList.remove('is-measuring');
    });
  };

  // Close the mobile popover when tapping a same-page anchor link.
  menu.addEventListener('click', (event) => {
    if (isWide) return;
    const link = event.target.closest('a[href*="#"]');
    if (!link) return;
    if (link.pathname === location.pathname && link.hash && typeof menu.hidePopover === 'function') {
      try {
        menu.hidePopover();
      } catch {
        // Ignore if already closed.
      }
    }
  });

  syncNavbar(true);
  if (document.fonts && document.fonts.ready) {
    document.fonts.ready.then(() => syncNavbar(true));
  }

  if ('ResizeObserver' in window) {
    const ro = new ResizeObserver(() => syncNavbar(false));
    ro.observe(header);
    ro.observe(menu);
  } else {
    window.addEventListener('resize', () => syncNavbar(false));
  }
}
