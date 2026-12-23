import type { Metadata } from "next";
import { HeadLinks } from "@/components/site/HeadLinks";
import { SiteNav } from "@/components/site/SiteNav";
import { siteViewport } from "@/components/site/viewport";
import { LangProvider } from "@/lib/i18n";
import "../globals.css";

// The sign-in page and the dashboard: not for search engines.
export const metadata: Metadata = {
  title: { default: "Nirmala node · Admin", template: "%s · Nirmala node" },
  description: "Publish and monitor kiosk firmware updates",
  robots: { index: false, follow: false },
};
export const viewport = siteViewport;

// Indonesian until the visitor picks English; <html lang> is set by LangProvider once the page is in the browser.
export default function AdminLayout({ children }: { children: React.ReactNode }) {
  return (
    <html lang="id" suppressHydrationWarning>
      <head><HeadLinks /></head>
      <body>
        <LangProvider>
          <SiteNav />
          {children}
        </LangProvider>
      </body>
    </html>
  );
}
