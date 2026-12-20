// The admin session token lives in localStorage. This file has no imports on purpose: the public pages read it too (to show "Dashboard"
// instead of "Admin login") without loading the rest of the API code.
const TOKEN_KEY = "washable-ota-token";

export function loadToken(): string | null {
  try {
    return window.localStorage.getItem(TOKEN_KEY);
  } catch {
    return null;
  }
}

export function saveToken(token: string | null): void {
  try {
    if (token) window.localStorage.setItem(TOKEN_KEY, token);
    else window.localStorage.removeItem(TOKEN_KEY);
  } catch {
    /* private mode: the session simply won't survive a reload */
  }
}
