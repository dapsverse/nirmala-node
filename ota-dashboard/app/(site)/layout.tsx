import type { Viewport } from "next";
import { SiteRoot } from "@/components/site/SiteRoot";

// The English landing page (/). The Indonesian one (/id) has its own root layout in (site-id), so each is served with the right <html lang>.
export const viewport: Viewport = { width: "device-width", initialScale: 1, themeColor: "#0a2e3e", colorScheme: "dark" };

export default function Layout({ children }: { children: React.ReactNode }) {
  return <SiteRoot lang="en">{children}</SiteRoot>;
}
