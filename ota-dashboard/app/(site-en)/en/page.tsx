import { Landing } from "@/components/site/Landing";
import { siteMetadata } from "@/components/site/metadata";

export const metadata = siteMetadata("en");

export default function Page() {
  return <Landing lang="en" />;
}
