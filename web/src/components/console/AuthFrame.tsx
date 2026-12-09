// Sign in, sign up and invitation pages: the form on the left, a render of
// the dock on the right (hidden on small screens, where the form comes first).
import s from "./console.module.css";

export function AuthFrame({ children }: { children: React.ReactNode }) {
  return (
    <div className={s.authPage}>
      <div className={s.authForm}>{children}</div>
      <figure className={s.authArt}>
        <picture>
          <source type="image/avif" srcSet="/media/dock-whole-800.avif 800w, /media/dock-whole-1400.avif 1400w" sizes="(min-width: 1280px) 560px, 40vw" />
          <img src="/media/dock-whole-800.webp" srcSet="/media/dock-whole-800.webp 800w, /media/dock-whole-1400.webp 1400w"
            sizes="(min-width: 1280px) 560px, 40vw" width={800} height={600} alt="" decoding="async" />
        </picture>
        <figcaption>
          <b>One dock per site.</b> It measures the sun with its own reference cell, sweeps the panel&apos;s I–V curve each noon, and sends the robot only when dust is the cause.
          <span>3D render, not a photo.</span>
        </figcaption>
      </figure>
    </div>
  );
}
