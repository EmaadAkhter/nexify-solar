import type { NextRequest } from "next/server";
import { withCsp } from "@/lib/csp";

export function proxy(request: NextRequest) {
  return withCsp(request);
}

export const config = {
  matcher: [
    {
      // Pages only: not API routes, static files or link prefetches.
      source: "/((?!api|_next/static|_next/image|media|favicon.ico|icon.svg|robots.txt|sitemap.xml).*)",
      missing: [
        { type: "header", key: "next-router-prefetch" },
        { type: "header", key: "purpose", value: "prefetch" },
      ],
    },
  ],
};
