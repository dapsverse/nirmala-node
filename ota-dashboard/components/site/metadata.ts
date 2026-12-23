import type { Metadata } from "next";
import { COPY } from "./copy";
import { HOME, type Lang } from "@/lib/lang";

// Vercel sets VERCEL_PROJECT_PRODUCTION_URL (the production domain) at build time; locally it is empty.
const origin = process.env.VERCEL_PROJECT_PRODUCTION_URL ? `https://${process.env.VERCEL_PROJECT_PRODUCTION_URL}` : "http://localhost:3000";

export function siteMetadata(lang: Lang): Metadata {
  const { title, description } = COPY[lang].meta;
  const path = HOME[lang];
  return {
    metadataBase: new URL(origin),
    title,
    description,
    alternates: { canonical: path, languages: { id: HOME.id, en: HOME.en, "x-default": HOME.id } },     // Indonesian is the default
    openGraph: { title, description, type: "website", siteName: "Nirmala node", locale: lang === "id" ? "id_ID" : "en_US", url: path },
    twitter: { card: "summary", title, description },
  };
}
