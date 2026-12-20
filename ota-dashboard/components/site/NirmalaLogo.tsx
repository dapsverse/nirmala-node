import { MARK, WORDMARK } from "./brand-paths";

/* The Nirmala logo, drawn from the same geometry as the kiosk's home screen (tools/brand/gen_svg.py). Colours come from CSS. */

export function Mark({ className }: { className?: string }) {
  return (
    <svg className={className} viewBox={MARK.viewBox} aria-hidden="true" focusable="false">
      <path d={MARK.d} fillRule="evenodd" />
    </svg>
  );
}

export function Wordmark({ className }: { className?: string }) {
  const [cx, cy, r] = WORDMARK.dot;
  return (
    <svg className={className} viewBox={WORDMARK.viewBox} aria-hidden="true" focusable="false">
      <path d={WORDMARK.d} fill="none" strokeWidth={WORDMARK.stroke} strokeLinecap="round" strokeLinejoin="round" />
      <circle cx={cx} cy={cy} r={r} />
    </svg>
  );
}
