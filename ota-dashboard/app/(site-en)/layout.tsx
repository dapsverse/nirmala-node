import { SiteRoot } from "@/components/site/SiteRoot";
import { siteViewport } from "@/components/site/viewport";

export const viewport = siteViewport;

export default function Layout({ children }: { children: React.ReactNode }) {
  return <SiteRoot lang="en">{children}</SiteRoot>;
}
