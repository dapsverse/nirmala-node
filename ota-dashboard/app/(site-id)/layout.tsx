import type { Viewport } from "next";
import { SiteRoot } from "@/components/site/SiteRoot";

export const viewport: Viewport = { width: "device-width", initialScale: 1, themeColor: "#0a2e3e", colorScheme: "dark" };

export default function Layout({ children }: { children: React.ReactNode }) {
  return <SiteRoot lang="id">{children}</SiteRoot>;
}
