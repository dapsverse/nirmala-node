import { prepareFlasher } from "./scripts/prepare-flasher.mjs";

// The flasher page needs ESP Web Tools and the site needs two fonts from node_modules. They are copied into public/ (not committed)
// whenever Next starts, so `next dev`, `next build` and Vercel's build all have them.
prepareFlasher();

/** @type {import('next').NextConfig} */
const nextConfig = {
  // tools/dashboard-shots builds into its own folder so it never touches the dev/Vercel build output
  distDir: process.env.NEXT_DIST_DIR || ".next",
  reactStrictMode: true,
  poweredByHeader: false,
  async redirects() {
    // Indonesian is the default language now and lives at / (English is /en). The old Indonesian address /id goes there.
    const rules = [{ source: "/id", destination: "/", permanent: true }];
    // No OTA backend (NEXT_PUBLIC_API_URL empty): there is nothing to sign in to, so the Admin area goes to the flasher.
    // Not permanent: set the variable and /login and /dashboard work again. Same rule as lib/features.ts (ADMIN_ENABLED).
    if (!(process.env.NEXT_PUBLIC_API_URL ?? "").trim()) {
      rules.push({ source: "/login", destination: "/flasher", permanent: false }, { source: "/dashboard", destination: "/flasher", permanent: false });
    }
    return rules;
  },
  async rewrites() {
    return [
      // The flasher is a static page (public/flasher/index.html). Its links are absolute (/flasher/...), so it works at /flasher and /flasher/.
      { source: "/flasher", destination: "/flasher/index.html" },
      // /backend-tester/ (public/backend-tester) calls the kiosk Machine API through this relay, because that API sends no CORS headers.
      // The page signs every request in the browser, so no secret passes through here; the backend rejects anything unsigned.
      { source: "/api/machine/v1/:path*", destination: "https://backend-nirmalah.web.id/machine/v1/:path*" },
    ];
  },
};
export default nextConfig;
