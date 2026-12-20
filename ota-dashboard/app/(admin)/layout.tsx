import type { Metadata, Viewport } from "next";
import "../globals.css";

// The sign-in page and the dashboard: not for search engines.
export const metadata: Metadata = {
  title: { default: "Nirmala node · Admin", template: "%s · Nirmala node" },
  description: "Publish and monitor kiosk firmware updates",
  robots: { index: false, follow: false },
};
export const viewport: Viewport = { width: "device-width", initialScale: 1, colorScheme: "light dark" };

export default function AdminLayout({ children }: { children: React.ReactNode }) {
  return (
    <html lang="en">
      <body>{children}</body>
    </html>
  );
}
