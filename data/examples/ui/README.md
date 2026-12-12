# FPS HUD (RML / RCSS)

Copy `FPSHud.rml` and `FPSHud.rcss` together into your project's `Assets/UI`
folder. Add a **Canvas** component to an object in the scene and set its RML
document to `UI/FPSHud.rml`. The RML document links the sibling stylesheet, so
leave the Canvas RCSS field empty (or remove the link from the document if you
prefer to assign the stylesheet through that field).

The HUD is a static visual starter: health, armor, ammo, squad, radar contacts,
objective progress, and key hints are sample values. Arbitrary RML elements do
not currently have a Luau data/event bridge, so edit the markup/style values to
customize them; they will not update from gameplay automatically. The layout is
anchored to the viewport and uses RmlUi-supported RCSS rather than browser-only
features or external images.
