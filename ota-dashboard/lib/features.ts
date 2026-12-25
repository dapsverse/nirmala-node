/** The Admin area (/login, /dashboard) needs the OTA backend. Without NEXT_PUBLIC_API_URL there is nothing to sign in to,
 *  so the Admin tab and links are hidden and /login + /dashboard go to /flasher (see next.config.mjs). Set the variable and they all come back.
 *  NEXT_PUBLIC_* is inlined at build time, so this is the same constant on the server and in the browser. */
export const ADMIN_ENABLED = Boolean((process.env.NEXT_PUBLIC_API_URL ?? "").trim());
