# Mockup: permission check on cell creation

**Design mockup, not a screenshot and not implemented.** Not binding: it illustrates
`doc/SECURITY.md` section 5a (TARGET v1, not locked, D-021).

Live canvas (owner's claude.ai account): https://claude.ai/artifact/AHRWXHJHJ2zG3tGu8PFbgY

Shows Shiro asking to start an AI-generated cell ("Photo Organizer") in the approval cell:
octagon cell, carbon title bar, Solar Orange rim, level marks, level selector (Low disabled for
AI-made cells), seven permissions granted or denied one by one, budget, Refuse / Start with a key
touch, audit-log footer.

Files: `Main.dc.html` and `canvas.json` are the canvas source (Design canvas format). The two
`/_blob/...` image URLs in it are assets stored on the canvas; their sources in this repo are
`src/app/desktop_builder/assets/wallpaper.png` (scaled to 1600 px, JPEG) and
`src/app/desktop_builder/assets/compass.png` (scaled to 256 px).
