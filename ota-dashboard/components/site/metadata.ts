import type { Metadata } from "next";
import { COPY, type Lang } from "./copy";

// Vercel sets VERCEL_PROJECT_PRODUCTION_URL (the production domain) at build time; locally it is empty.
const origin = process.env.VERCEL_PROJECT_PRODUCTION_URL ? `https://${process.env.VERCEL_PROJECT_PRODUCTION_URL}` : "http://localhost:3000";

export function siteMetadata(lang: Lang): Metadata {
  const { title, description } = COPY[lang].meta;
  const path = lang === "id" ? "/id" : "/";
  return {
    metadataBase: new URL(origin),
    title,
    description,
    alternates: { canonical: path, languages: { en: "/", id: "/id", "x-default": "/" } },
    openGraph: { title, description, type: "website", siteName: "Nirmala node", locale: lang === "id" ? "id_ID" : "en_US", url: path },
    twitter: { card: "summary", title, description },
  };
}
