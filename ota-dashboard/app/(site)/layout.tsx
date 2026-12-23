import { SiteRoot } from "@/components/site/SiteRoot";
import { siteViewport } from "@/components/site/viewport";

// The Indonesian landing page: the main address (/), because Indonesian is the default language. The English one (/en) has its own root layout
// in (site-en), so each is served with the right <html lang>.
export const viewport = siteViewport;

export default function Layout({ children }: { children: React.ReactNode }) {
  return <SiteRoot lang="id">{children}</SiteRoot>;
}
