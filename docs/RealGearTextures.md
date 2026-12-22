# Real gear: the textures for Krea-2

History since 2026-12-22: the amps and cabinets are `tools/blender/gear_lineup.py`'s, with generated textures, and the
pedals `decal_pedals.py`'s; nothing the plugin shows uses these photos any more, and `tools/blender/textures/` was deleted the same day (the owner has
backups; Architecture decisions log 55).

The owner's plan (2026-12-09): every amp head, combo, cabinet and pedal in Lunar Rig rendered in Blender
(`tools/blender/render_amp.py`, `tools/blender/render_gear.py`), the way the Darksun heads are, replacing the
Krea-2 photos and the alien look. The lineup is inspired by the whole range of real gear that exists today, but every
maker is invented, with its own name and badge, and no real logo, name or signature detail is copied (the Darksun
heads are "a play on a well-known British maker; nothing of theirs is copied").

Blender builds the shapes, knobs, switches, lettering and badges. Krea-2 supplies the surfaces: the vinyl, cloth,
wood, metal and paint that are hard to model and easy to photograph. The number of textures needed depends on how many
materials there are, not on how many models: thirty heads can share one black vinyl.

## How many

**28 new textures**, plus the 3 already in `tools/blender/textures/` (`tolex.webp`, black pebbled vinyl;
`grille.webp`, black and silver basket weave; `brushed.webp`, brushed aluminium). The list covers every maker's look
below. Five more are optional (at the end).

| Group | New | What for |
|---|---|---|
| Amp and cab coverings | 11 | The vinyl, tweed, carpet, paint and wood an amp is covered in |
| Grille cloths and grilles | 9 | What's in front of the speakers |
| Panels and plates | 1 | Diamond plate |
| Pedal finishes | 6 | Hammertone, sparkle, wrinkle, raw aluminium, powder coat, rubber treadle |
| Hardware | 1 | Leather handles |

## How to make them

- Make each one **square, 2048 × 2048 or more**, seamless if Krea-2 offers it; the render script blends the edges
  together anyway, as it does for the current three (`seamless()` in `render_amp.py`).
- Make **2 to 4 of each** and keep the best: even, flat light, no hot spot, the pattern the same size all over.
- **Neutral grey where the colour varies** (marked *tintable*): Blender tints it, so one hammertone serves every colour
  of pedal. In the real colour where the colour is the material (tweed, oxblood cloth, orange vinyl).
- Save them as WebP or PNG into `tools/blender/textures/` under the names given (`tolex-bronco-black.webp`...).
- The scale matters: each prompt says how much of the real thing one image covers, so the weave or grain comes out the
  right size on a 70 cm amp.

Every prompt ends with the same words, so they all come out flat and even:

> seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame, even soft
> diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro detail,
> high resolution

They're written out in full below, so each prompt can be copied whole.

## Amp and cab coverings (11)

**1. `tolex-bronco-black.webp`**: smooth black vinyl (the American blackface look, and the modern American high-gain
amps' black bronco). About 15 cm across.

> close-up of black textured amplifier vinyl covering, fine shallow leather-like grain, smaller and smoother than
> pebbled levant, slight satin sheen, deep black, seamless tileable texture, orthographic straight-down view, perfectly
> flat surface filling the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges,
> no text, no logos, photographic macro detail, high resolution

**2. `tolex-cream-rough.webp`**: cream or blonde textured vinyl (the early-60s blonde amps, white British stacks,
cream boutique amps). About 15 cm across.

> close-up of cream white textured amplifier vinyl covering, rough pebbled leather-like grain, warm ivory blonde
> colour, slightly aged, matte, seamless tileable texture, orthographic straight-down view, perfectly flat surface
> filling the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no
> logos, photographic macro detail, high resolution

**3. `tolex-brown.webp`**: chocolate brown textured vinyl (the early-60s brownface amps, some boutique amps). About
15 cm across.

> close-up of dark chocolate brown textured amplifier vinyl covering, fine pebbled leather-like grain, rich warm brown,
> slight satin sheen, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the
> whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
> photographic macro detail, high resolution

**4. `tolex-oxblood.webp`**: oxblood, deep burgundy pebbled vinyl (boutique and custom-shop amps). About 15 cm across.

> close-up of oxblood deep burgundy red textured amplifier vinyl covering, pebbled levant leather-like grain, dark wine
> red, slight satin sheen, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling
> the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
> photographic macro detail, high resolution

**5. `tolex-orange.webp`**: bright orange vinyl with a fine woven emboss (the British orange amps). About 15 cm across.

> close-up of bright orange amplifier vinyl covering with a fine basket-weave embossed texture, saturated warm orange,
> slight sheen, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole
> frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic
> macro detail, high resolution

**6. `tolex-diamond-black.webp`**: black vinyl embossed with small diamonds (the British chime combos). About 12 cm
across.

> close-up of black amplifier vinyl covering embossed with a small regular diamond pattern, diamonds about 4 mm wide,
> deep black with a soft sheen on the raised edges, seamless tileable texture, orthographic straight-down view,
> perfectly flat surface filling the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective,
> no edges, no text, no logos, photographic macro detail, high resolution

**7. `tolex-blue-check.webp`**: navy and black check vinyl (the classic American bass amps). About 12 cm across.

> close-up of navy blue and black checked amplifier vinyl covering, a small woven check pattern in dark blue and black,
> fine embossed grain, slight sheen, seamless tileable texture, orthographic straight-down view, perfectly flat surface
> filling the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no
> logos, photographic macro detail, high resolution

**8. `tweed.webp`**: lacquered tweed (the 50s American amps, and today's tweed reissues and boutique amps). About 15
cm across.

> close-up of lacquered tweed linen amplifier covering, diagonal twill weave in tan, cream and brown threads, aged
> amber shellac lacquer, slightly yellowed vintage look, seamless tileable texture, orthographic straight-down view,
> perfectly flat surface filling the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective,
> no edges, no text, no logos, photographic macro detail, high resolution

**9. `carpet-black.webp`**: black cabinet carpet (road bass cabs, some 80s and 90s amps). About 15 cm across.

> close-up of black low-pile cabinet carpet covering, short dense nylon fibres, slightly fuzzy, deep black, the kind
> used on speaker cabinets, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling
> the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
> photographic macro detail, high resolution

**10. `duratex.webp`**: roller-textured paint, *tintable* (modern lightweight bass cabs and some boutique heads). About
15 cm across.

> close-up of mid grey roller-textured cabinet paint, an orange-peel stipple texture like a speaker cabinet coating,
> matte, uniform neutral grey, seamless tileable texture, orthographic straight-down view, perfectly flat surface
> filling the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no
> logos, photographic macro detail, high resolution

**11. `wood-walnut.webp`**: figured hardwood (the hardwood-cabinet options of the American high-gain makers, boutique
combos, wooden panels). About 40 cm across, the grain running left to right.

> close-up of oiled figured walnut hardwood, straight grain running horizontally with some curl, rich brown with darker
> streaks, satin oil finish, a wide plank surface, seamless tileable texture, orthographic straight-down view,
> perfectly flat surface filling the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective,
> no edges, no text, no logos, photographic macro detail, high resolution

## Grille cloths and grilles (9)

**12. `grille-salt-pepper.webp`**: salt and pepper cloth (70s British stacks, American high-gain combos). About 12 cm
across.

> close-up of salt and pepper speaker grille cloth, a coarse weave of black and off-white threads giving a speckled
> grey look, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame,
> even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro
> detail, high resolution

**13. `grille-silver-sparkle.webp`**: silver sparkle cloth (the 60s and 70s American blackface and silverface
combos). About 12 cm across.

> close-up of silver sparkle speaker grille cloth, a fine weave of silver, light grey and pale turquoise blue threads
> with a subtle glittering metallic thread, seamless tileable texture, orthographic straight-down view, perfectly flat
> surface filling the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no
> text, no logos, photographic macro detail, high resolution

**14. `grille-wheat.webp`**: wheat cloth (brownface combos, some boutique amps). About 12 cm across.

> close-up of wheat coloured speaker grille cloth, a woven pattern of light gold and tan threads, warm beige, slightly
> coarse, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame,
> even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro
> detail, high resolution

**15. `grille-oxblood.webp`**: oxblood cloth (blonde combos, cream boutique amps). About 12 cm across.

> close-up of oxblood speaker grille cloth, a woven pattern of dark red-brown and maroon threads with a faint gold
> fleck, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame,
> even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro
> detail, high resolution

**16. `grille-tweed-stripe.webp`**: the striped cloth of the 50s tweed combos. About 15 cm across, the stripes
running up and down.

> close-up of vintage striped speaker grille cloth, vertical stripes of maroon, brown and gold threads, a slightly
> loose woven texture, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the
> whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
> photographic macro detail, high resolution

**17. `grille-diamond-fawn.webp`**: fawn diamond cloth (the British chime combos). About 15 cm across.

> close-up of fawn diamond pattern speaker grille cloth, a woven repeating diamond lattice in beige, tan and dark brown
> threads, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame,
> even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro
> detail, high resolution

**18. `grille-beige-basket.webp`**: beige basket weave (the British orange amps). About 12 cm across.

> close-up of beige basket weave speaker grille cloth, a coarse woven pattern of cream and light tan threads, natural
> linen look, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole
> frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic
> macro detail, high resolution

**19. `grille-black-jute.webp`**: plain black cloth (the modern high-gain makers, German and American, most bass cabs
and practice amps). About 12 cm across.

> close-up of plain black speaker grille cloth, a tight woven jute-like texture, very dark charcoal black threads with
> barely visible weave, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the
> whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
> photographic macro detail, high resolution

**20. `grille-perforated.webp`**: a perforated steel grille, *tintable* (bass cabs, practice amps, modern combos).
About 15 cm across.

> close-up of a perforated steel speaker grille, a regular staggered pattern of small round holes about 4 mm wide,
> matte mid grey powder-coated metal, the holes deep black, seamless tileable texture, orthographic straight-down view,
> perfectly flat surface filling the whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective,
> no edges, no text, no logos, photographic macro detail, high resolution

## Panels and plates (1)

**21. `diamond-plate.webp`**: chrome diamond plate (the American high-gain amps' fronts and cab corners). About 25 cm
across.

> close-up of polished aluminium diamond plate, raised diagonal treads in a regular pattern, bright silver metal with
> soft reflections, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the
> whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
> photographic macro detail, high resolution

The panels that are plain metal (gold, black anodized, chrome) come from `brushed.webp`, tinted, as the Darksun
Solstice's gold panel does.

## Pedal finishes (6)

Plain gloss and matte paints are done in Blender; these are the finishes with a texture of their own. Most are
*tintable*: one image serves every colour.

**22. `pedal-hammertone.webp`**: hammertone paint, *tintable* (vintage-style and boutique pedals). About 8 cm across.

> close-up of hammertone hammered paint finish on metal, a mottled dimpled metallic texture like hammered metal, mid
> silver grey, glossy, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the
> whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
> photographic macro detail, high resolution

**23. `pedal-sparkle.webp`**: metal-flake paint, *tintable* (sparkle editions, boutique pedals). About 6 cm across.

> close-up of metal flake sparkle paint under clear coat, dense fine silver glitter flakes catching light, neutral
> silver grey, glossy, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the
> whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
> photographic macro detail, high resolution

**24. `pedal-wrinkle.webp`**: wrinkle (crinkle) finish (vintage black pedals and test gear). About 6 cm across.

> close-up of black wrinkle crinkle paint finish on metal, a fine irregular wrinkled texture, satin black, seamless
> tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame, even soft diffuse
> lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro detail, high
> resolution

**25. `pedal-raw-aluminium.webp`**: bead-blasted raw aluminium (the unpainted pedals of the big New York maker,
boutique raw boxes). About 8 cm across.

> close-up of bead-blasted raw aluminium, a fine uniform satin matte grain, light silver grey, slightly speckled,
> seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame, even
> soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro
> detail, high resolution

**26. `pedal-powder.webp`**: fine powder coat, *tintable* (most pedals: a subtle orange peel that makes plain paint
look real). About 6 cm across.

> close-up of smooth powder-coated metal, a very subtle fine orange-peel texture, satin finish, uniform neutral mid
> grey, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame,
> even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro
> detail, high resolution

**27. `rubber-treadle.webp`**: the rubber grip on a wah or expression pedal's treadle. About 10 cm across.

> close-up of a black rubber grip pad, a raised pattern of small ribs and dots for grip, matte black rubber with slight
> wear, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame,
> even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro
> detail, high resolution

## Hardware (1)

**28. `leather-black.webp`**: black leather (strap handles on combos and heads). About 10 cm across.

> close-up of black leather, a fine natural grain with small pores and faint creases, satin sheen, deep black, seamless
> tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame, even soft diffuse
> lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro detail, high
> resolution

## Optional (5)

Nice to have; tints of the others can stand in.

- `tolex-red.webp`: bright red levant vinyl (custom-colour British stacks).
  > close-up of bright red textured amplifier vinyl covering, pebbled levant leather-like grain, saturated red, slight
  > satin sheen, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole
  > frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
  > photographic macro detail, high resolution
- `tolex-rhino-blue.webp`: blue "rhino hide" vinyl (the 60s American student amps).
  > close-up of blue rhino hide amplifier vinyl covering, a coarse irregular crackled leather texture, medium royal
  > blue, slight sheen, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the
  > whole frame, even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos,
  > photographic macro detail, high resolution
- `anodized-black.webp`: black anodized aluminium (modern panels).
  > close-up of black anodized aluminium, a very fine brushed grain under a deep satin black anodized finish, seamless
  > tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame, even soft
  > diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic macro detail,
  > high resolution
- `grille-black-silver-stripe.webp`: black cloth with a thin silver thread (the 80s British and American heads).
  > close-up of black speaker grille cloth with thin horizontal silver threads woven in at regular intervals, tight
  > weave, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame,
  > even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic
  > macro detail, high resolution
- `tolex-snakeskin.webp`: black embossed snakeskin vinyl (modern boutique and signature amps).
  > close-up of black amplifier vinyl embossed with a snakeskin scale pattern, deep black with a soft sheen on the
  > scales, seamless tileable texture, orthographic straight-down view, perfectly flat surface filling the whole frame,
  > even soft diffuse lighting, no shadows, no vignette, no perspective, no edges, no text, no logos, photographic
  > macro detail, high resolution

## Received (owner, 2026-12-09)

The owner made them in this doc's order: Krea-2's file NN is item NN, except 20 (perforated grille), 21 (diamond
plate) and 27 (treadle rubber), which were left out, and 29 extras (34-62) made beside them, which fill those gaps
and add metals. `tools/blender/import_textures.py DIR` names them (its `NAMES` table), divides out each photo's
lighting and saves them to `tools/blender/textures/` as WebP; `gear_common.prepare_textures()` makes each seamless
for the renders. The extras: brushed steel, aluminium, black, red, dark vertical and iridescent, engine turning,
swirl steel, satin gray, anodized red and gold, diamond plate (38, standing in for 21), black, gray and wire mesh
grilles (43 for 20), matte black, black stone, black croc vinyl, treadle rubber (48 for 27), relic rust and bronze,
black metal flake and gray hammertone.

## The lineup built from them

`tools/blender/render_lineup.py` (owner, 2026-12-09: "every pedal or gear must have its own unique image, and many
left over to choose alternates"; heavy metal well represented). Invented makers, each after a real one's look,
with lettering in open fonts (`tools/blender/fonts/`); no real names or logos. Real names appear only in the
comments saying what inspired each.

- **Pedals** (`gear_pedals.py`, the table in `gear_pedal_table.py`): 144, `rpedal-<n>`. The first 104 are one per
  block type (each type's own, `renderedTypePedal()`); the other 40 are spares, many of them for metal (HM-2-style
  chainsaws, boutique high-gain boxes, noise gates, black-on-black and blackletter lettering), which NAM pedal
  captures pick among. Makers: KAZE (the Japanese big-plate compacts), BRANDT (the budget plastic copies), ARATA
  (the green overdrive), NARWHAL (the illustrated boutique), NUMERA (the digital boxes and the whammy), BARROW (the
  small American boxes and the wah), Ventura (the American amp maker's pedals), HUDSON (the New York raw boxes),
  STRATA (the big digital boxes), TREMOR (the hand-made, painted ones), VERMIN (the distortion box), Zyvex (the
  hand-painted fuzz), MINIMO (the micro pedals), OBSIDIAN and Hellion (metal), TERRA, Monarch, IRONCLAD, SORA,
  ROTUNDA (the round fuzz), ABYSSAL (the bass boutique), TALON, RIFT, STAHL, FALKE, LYRA and DARKSUN. Families:
  compact, wedge, mini, small American box, plate, plastic, screamer, big, wide, round, treadle and volume.
- **Heads** (`gear_amps.py`): 23, `head-<n>`, with style tags for the defaults. **Combos**: 21, `combo-<n>`.
  **Cabinets**: 41, `r<size>-<n>`, in nine sizes (1x10, 2x10, 4x10, 8x10, 1x15, 2x15, 1x12, 2x12, 4x12; 16 of them
  4x12s). **Half stacks**: 21, `hstack-<n>`, a head on a cab. Makers after British plexi and 800-series stacks,
  the British orange amps, the American high-gain heads, the guitar hero's amp maker, the Californian high-gain and
  boutique makers, the German high-gain makers, the British high-power heads, the overdrive specials, the big
  American maker's tweed, brown, blonde and black amps, the British chime combos, the Japanese clean combo, practice
  amps and the bass makers.

`render_lineup.py [pedals heads combos cabs stacks] --out DIR --skip-done` renders them (about a minute each; the
whole lineup is an overnight run, resumable); `--sheets` lays them on contact sheets; `--install` (or
`--faces-only --install` from renders already made) puts the images in `resources/` and the faces in
`src/ui/PedalFaces.cpp`. Not done yet: slant cabs, the treadles' rocking (their knobs turn, the treadle doesn't).

## The lineup these cover (the plan, before the textures came)

A sketch of the full suite, by the real gear each is inspired by, with an invented maker each. The shapes come from
Blender; the textures above are named in brackets. Real names are only used here, to say what each family is
inspired by. They're never used in the plugin.

**Heads (about 24)**: British plexi and 800-series stacks (black levant, salt-and-pepper or black-silver cloth, gold
or brushed panel); the British orange amps (orange vinyl, beige basket cloth, a picture-frame panel); the British
high-power heads with big white panels (black vinyl, black cloth); American high-gain (black bronco, diamond plate
front, black jute; hardwood option); American 5150-style (black bronco, black jute, a wide black panel); German
high-gain (black bronco, black cloth, chrome trim); boutique Dumble- and Two-Rock-style (black or brown vinyl,
silver or wheat cloth, wood); British chime heads (diamond black vinyl, fawn diamond cloth); modern bass heads (black,
perforated grille or plain); and the six Darksun heads already done.

**Combos (about 20)**: tweed (tweed, striped cloth), brownface (brown vinyl, wheat cloth), blonde (cream vinyl,
oxblood cloth), blackface and silverface (black bronco, silver sparkle), British chime (diamond black, fawn diamond),
American high-gain combos (black bronco or hardwood, black jute), the Japanese clean solid-state combo (black,
black-silver cloth), student amps (rhino blue), modern practice amps (black, perforated grille), bass combos (black
carpet or duratex, perforated grille).

**Cabinets (about 14, which IR blocks show too)**: 1x10, 1x12, 2x10, 2x12, 4x10, 4x12 (straight and slant), 8x10,
1x15, 2x15, each in a few of the coverings and cloths above. The 4x12 matters most: most IRs are of one.

**Half stacks**: any head on a matching cab, built from the two; no extra textures.

**Pedals (every built-in pedal type, about 130, plus generic ones for NAM captures)**: compact die-cast boxes (the
Japanese maker's big-plate style, the New York maker's raw and painted boxes, the classic compact 1590B and 125B
boxes, the green overdrive's shape), with gloss and matte paint, hammertone, sparkle, wrinkle, raw aluminium and
powder coat; treadles (wah, whammy, volume) with the rubber grip. Like the six rendered pedals, their knobs turn
whatever the block's controls are, and the block's name is printed by the plugin.

### What it would take

- **Textures**: the 28 above (an afternoon in Krea-2).
- **Modelling**: `render_gear.py` grows from one shape per kind to a few families: the head and combo builder gets
  panel styles (a panel along the front, a front panel above the grille, a picture-frame panel, a diamond-plate
  front, a slanted top panel), knob families (chicken heads, skirted numbered knobs, gold caps, Davies-style
  knurled knobs, black pointer knobs), switch and jewel lamp styles, and badges (each invented maker's lettering and
  emblem). The cab builder gets sizes, slant tops and the piping and corner styles. The pedal builder gets enclosure
  shapes, knob layouts (one to six knobs, small toggles) and treadles. Amps with their controls on top (the British
  chime combos) need a camera tilted a little down to show them, or their knobs moved to the front.
- **Rendering**: about 3 minutes a model on this machine at the current quality, so a full suite of 200 or so is an
  overnight run.
- **Wiring in**: the plugin already takes rendered heads, combos, half stacks and pedals with turning knobs and lit
  lamps (`PedalFaces.cpp`'s RENDERED markers, written by `--install`); the old photos stay pickable, and new images
  are added as new numbers so nobody's picked image changes.
