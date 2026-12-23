import { ApiError } from "./api";
import type { T } from "./i18n";
import type { Lang } from "./lang";
import { serverError } from "./serverText";

/** A failed request, in the current language. The failures every request can have are translated here, and the server's own messages by
 *  the rules in serverText.ts; a message with no rule is shown as it came, in English. */
export function errorText(error: unknown, t: T, fallback?: string): string {
  if (error instanceof ApiError) {
    if (error.status === 0) return t("Cannot reach the OTA server. Is the Cloudflare tunnel up?", "Server OTA tidak terjangkau. Apakah tunnel Cloudflare menyala?");
    if (error.status === 429) return t("Too many attempts. Wait a minute and try again.", "Terlalu banyak percobaan. Tunggu semenit, lalu coba lagi.");
  }
  if (error instanceof Error && error.message) return serverError(error.message, t("en", "id") as Lang);
  return fallback ?? t("The request failed.", "Permintaan gagal.");
}
