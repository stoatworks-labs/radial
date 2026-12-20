/**
 * Radial — browser demo.
 *
 * Slotted plates turning over a light. Up to four plates (Spokes, Spiral, Log
 * Spiral or Rings), each a field whose slot edges are the integer crossings of
 * f(r, a), each turned by its own gear to one drive ring, combined as
 * Intersect, Union or Exclusive. SW Radial (RI01) is the aperture as light on
 * transparency; SW Radial Over (RI02) shows the clip only through it.
 *
 * Two halves, not equally faithful:
 *
 *   **The GPU half is the plugin's own GLSL.** `shaders.js` is kVersion,
 *   kCommon, kQuadVertex and kApertureFragment from `source/Shaders.cpp`,
 *   spliced across by `demo/tools/check_shaders.py --write` and compared
 *   character for character by the same script. It is assembled as
 *   `Assemble()` assembles it and run as the plugin's one pass, with the
 *   uniforms `RadialPlugin::ProcessOpenGL` sets.
 *
 *   **The CPU half is a port**, checked by nobody but a reader: Controls.cpp's
 *   conversions, `PlateClock` (each plate's own accumulator, wrapped every
 *   frame, in double — JavaScript numbers are doubles), the angle sum, the
 *   light colour (`hueToRgb`, saturation, brightness) and the jump rule.
 *
 * ---------------------------------------------------------------------------
 * Decisions this page made, and why
 * ---------------------------------------------------------------------------
 *
 * **The source is premultiplied after the plugin's pass, by the page.** The
 * plugin writes STRAIGHT alpha, which is what Arena reads from a source, and
 * where nothing is lit its colour is the light's at alpha 0. The browser's
 * canvas is premultiplied, so drawn as it stands that colour would add white
 * light everywhere the aperture is closed. So the plugin's pass draws into an
 * RGBA8 buffer, exactly as it would into the host's, and one pass of the
 * page's own (PRESENT below, not the plugin's) multiplies colour by alpha on
 * the way to the canvas. The Over is premultiplied in and out already, and
 * goes through the same present pass with its multiply turned off.
 *
 * **Count is a slider**, 1 to 48, as in the plugin (a STANDARD 0..1 after
 * v0.1.0, which had an integer Slots, so a host can ramp it); Slot Morph says what a count between two
 * whole numbers draws, and at Step it is rounded, as v0.1.0's whole count was.
 *
 * **Both plugins, one page.** One class with a flag in the plugin, each
 * declaring its own controls (`HostOrder()`); the Plugin dropdown is a new
 * instance at that constructor's defaults. `?plugin=over` opens the effect.
 *
 * **The clock is the kit's**: seconds from frame deltas, already in seconds,
 * so the plugin's seconds-or-milliseconds vote is not ported. The jump rule
 * is: a step backwards or over a second passes no time.
 *
 * **The About block is not a parameter here**, as on every page in the suite.
 */

import { mountDemo } from './vendor/demo.js';
import { Program, PassBuffer, bindTexture } from './vendor/gl.js';
import * as S from './shaders.js';

const f32 = Math.fround;

//===========================================================================
// Controls.cpp, ported.
//===========================================================================

const PLATES = 4;
const clamp01 = (v) => Math.min(1, Math.max(0, v));
const linear = (v, low, high) => low + (high - low) * clamp01(v);
const inverseLinear = (value, low, high) => f32(Math.min(1, Math.max(0, (value - low) / (high - low))));
/** std::lround: half away from zero. */
const lround = (v) => (v < 0 ? -Math.round(-v) : Math.round(v));
const kMaxDrive = 2.0;
const kSizeLow = 0.05;
const kSizeHigh = 1.5;
const kMinSlots = 1;
const kMaxSlots = 48;

const SizeFromParam = (v) => linear(v, kSizeLow, kSizeHigh);
const ParamFromSize = (s) => inverseLinear(s, kSizeLow, kSizeHigh);
const BoreFromParam = (v) => clamp01(v);
const CentreFromParam = (v) => linear(v, -1.0, 1.0);
const SoftnessFromParam = (v) => { const s = clamp01(v); return 64.0 * s * s; };
function DriveFromParam(v) {
  const x = 2.0 * clamp01(v) - 1.0;
  return Math.sign(x) * kMaxDrive * x * x;
}
function ParamFromDrive(tps) {
  const x = Math.sqrt(Math.min(Math.abs(tps) / kMaxDrive, 1.0));
  return f32(0.5 + 0.5 * (tps < 0 ? -x : x));
}
const DrivePositionFromParam = (v) => clamp01(v);
const WidthFromParam = (v) => linear(v, 0.02, 0.98);
const ParamFromWidth = (w) => inverseLinear(w, 0.02, 0.98);
const TwistFromParam = (v) => linear(v, -3.0, 3.0);
const ParamFromTwist = (t) => inverseLinear(t, -3.0, 3.0);
const GearFromParam = (v) => linear(v, -4.0, 4.0);
const ParamFromGear = (g) => inverseLinear(g, -4.0, 4.0);
const PhaseFromParam = (v) => clamp01(v);
const SlotsFromParam = (v) => linear(v, kMinSlots, kMaxSlots);
const ParamFromSlots = (n) => inverseLinear(n, kMinSlots, kMaxSlots);
const OptionIndex = (value, count) => Math.min(count - 1, Math.max(0, lround(value)));

function WrapTurns(turns) {
  const w = turns - Math.floor(turns);
  return w >= 1.0 ? 0.0 : w;
}

/** Hue as clamped triangles (no trig), 0..1 round the wheel from red. */
function hueToRgb(hue) {
  const h = 6.0 * (hue - Math.floor(hue));
  return [
    clamp01(Math.abs(h - 3.0) - 1.0),
    clamp01(2.0 - Math.abs(h - 2.0)),
    clamp01(2.0 - Math.abs(h - 4.0)),
  ];
}

/** The plates' metal, linear light. */
const kMetal = [0.16, 0.165, 0.18];
/** Host seconds: a bigger forward step, or any backward one, is a jump. */
const kMaxFrameDelta = 1.0;

const SHAPE_NAMES = ['Off', 'Spokes', 'Spiral', 'Log Spiral', 'Rings'];
const COMBINE_NAMES = ['Intersect', 'Union', 'Exclusive'];
const RIM_NAMES = ['Disc', 'Frame'];
const MORPH_NAMES = ['Step', 'Grow', 'Blend'];

//===========================================================================
// The constructor's defaults: the lens.
//===========================================================================

const PLATE_DEFAULTS = [
  { shape: 1, slots: 12, width: 0.25, twist: 0.0, gear: 0.0, phase: 0.0 },
  { shape: 2, slots: 12, width: 0.25, twist: 0.75, gear: 1.0, phase: 0.0 },
  { shape: 0, slots: 5, width: 0.5, twist: 0.0, gear: 0.5, phase: 0.0 },
  { shape: 0, slots: 7, width: 0.4, twist: -1.0, gear: -0.5, phase: 0.0 },
];

const COMMON_DEFAULTS = {
  apertureSize: ParamFromSize(0.9),
  rim: 1,
  bore: 0,
  centreX: 0.5,
  centreY: 0.5,
  combine: 0,
  softness: 0,
  morph: 0,
  drive: ParamFromDrive(0.08),
  drivePosition: 0,
};
PLATE_DEFAULTS.forEach((p, i) => {
  const k = `p${i + 1}`;
  COMMON_DEFAULTS[`${k}shape`] = p.shape;
  COMMON_DEFAULTS[`${k}slots`] = ParamFromSlots(p.slots);
  COMMON_DEFAULTS[`${k}width`] = ParamFromWidth(p.width);
  COMMON_DEFAULTS[`${k}twist`] = ParamFromTwist(p.twist);
  COMMON_DEFAULTS[`${k}gear`] = ParamFromGear(p.gear);
  COMMON_DEFAULTS[`${k}phase`] = p.phase;
  COMMON_DEFAULTS[`${k}invert`] = 0;
});
const DEFAULTS = {
  source: { ...COMMON_DEFAULTS, lightHue: f32(0.1), lightSat: 0, brightness: 1, plateShade: 0 },
  over: { ...COMMON_DEFAULTS, backdrop: 0, mix: 1 },
};

const query = new URLSearchParams(window.location.search);
const initialVariant = query.get('plugin') === 'over' ? 'over' : 'source';

//===========================================================================
// The renderer.
//===========================================================================

/** The page's own pass, not the plugin's: straight alpha to the canvas's premultiplied. */
const PRESENT = `#version 410 core
uniform sampler2D Plugin;
uniform int Premultiply;
out vec4 FragColour;
void main()
{
	vec4 c = texelFetch( Plugin, ivec2( gl_FragCoord.xy ), 0 );
	FragColour = Premultiply == 1 ? vec4( c.rgb * c.a, c.a ) : c;
}
`;

function createRenderer(gl, quad) {
  const vertex = S.kVersion + S.kQuadVertex;
  const aperture = new Program(gl, vertex, S.kVersion + S.kCommon + S.kApertureFragment, 'aperture');
  const present = new Program(gl, vertex, PRESENT, 'present (the page’s)');
  const target = new PassBuffer(gl, { filter: 'nearest' });

  // The plugin's blankClip: a 1 x 1 transparent texture for the source's sampler.
  const blank = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, blank);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(4));
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.bindTexture(gl.TEXTURE_2D, null);

  // PlateClock, and the instance it belongs to.
  let accumulated = [0, 0, 0, 0];
  let lastNow = -1;
  let instanceVariant = null;
  let stats = null;

  return {
    get stats() { return stats; },

    render({ input, params, width, height, time, variant }) {
      const isEffect = variant === 'over';
      if (instanceVariant !== variant) {
        accumulated = [0, 0, 0, 0];
        lastNow = -1;
        instanceVariant = variant;
      }
      const host = (id) => f32(params.get(id));

      // Time: a backwards or large step is a jump, and no time passes across it.
      let dt = 0;
      if (lastNow >= 0) {
        const step = time - lastNow;
        if (step >= 0 && step <= kMaxFrameDelta) dt = step;
      }
      lastNow = time;

      const gears = [];
      for (let i = 0; i < PLATES; ++i) gears.push(GearFromParam(host(`p${i + 1}gear`)));
      const tps = DriveFromParam(host('drive'));
      if (dt > 0 && tps !== 0) {
        for (let i = 0; i < PLATES; ++i) accumulated[i] = WrapTurns(accumulated[i] + gears[i] * tps * dt);
      }
      const position = DrivePositionFromParam(host('drivePosition'));

      const morph = OptionIndex(host('morph'), MORPH_NAMES.length);
      const shape = new Int32Array(PLATES);
      const invert = new Int32Array(PLATES);
      const slots = new Float32Array(PLATES);
      const widths = new Float32Array(PLATES);
      const twist = new Float32Array(PLATES);
      const angle = new Float32Array(PLATES);
      for (let i = 0; i < PLATES; ++i) {
        const k = `p${i + 1}`;
        shape[i] = OptionIndex(host(`${k}shape`), SHAPE_NAMES.length);
        invert[i] = host(`${k}invert`) > 0.5 ? 1 : 0;
        // Step is the whole count (std::round: every count here is positive).
        const count = SlotsFromParam(host(`${k}slots`));
        slots[i] = morph === 0 ? Math.round(count) : count;
        widths[i] = WidthFromParam(host(`${k}width`));
        twist[i] = TwistFromParam(host(`${k}twist`));
        angle[i] = WrapTurns(accumulated[i] + gears[i] * position + PhaseFromParam(host(`${k}phase`)));
      }

      const halfShort = 0.5 * Math.min(width, height);
      const radiusPx = SizeFromParam(host('apertureSize')) * halfShort;
      const centre = [
        0.5 * width * (1.0 + CentreFromParam(host('centreX'))),
        0.5 * height * (1.0 + CentreFromParam(host('centreY'))),
      ];
      const borePx = BoreFromParam(host('bore')) * radiusPx;
      const halfPx = 0.5 + SoftnessFromParam(host('softness'));

      // The Over declares no Look controls of the source's; it keeps their
      // constructor values (Saturation 0, Brightness 1: white) and never reads them.
      const sat = isEffect ? 0 : clamp01(host('lightSat'));
      const brightness = isEffect ? 1 : clamp01(host('brightness'));
      const light = hueToRgb(isEffect ? f32(0.1) : host('lightHue')).map((c) => brightness * (1.0 + sat * (c - 1.0)));

      // The plugin's one pass, into an RGBA8 buffer standing in for the host's.
      target.ensure(width, height);
      target.bind();
      gl.disable(gl.BLEND);
      aperture.use();
      bindTexture(gl, 0, isEffect ? input.texture : blank);
      aperture.setSampler('InputTexture', 0);
      aperture.set('ViewOrigin', 0, 0);
      aperture.set('Centre', centre[0], centre[1]);
      aperture.set('RadiusPx', radiusPx);
      aperture.set('BorePx', borePx);
      aperture.set('HalfPx', halfPx);
      aperture.setInt('CombineMode', OptionIndex(host('combine'), COMBINE_NAMES.length));
      aperture.setInt('RimMode', OptionIndex(host('rim'), RIM_NAMES.length));
      aperture.setInt('MorphMode', morph);
      aperture.setInt('KeepRimForTest', 0);
      aperture.setInt('GrowPopsForTest', 0);
      aperture.setInt('BlendSwapForTest', 0);
      gl.uniform1iv(aperture.location('Shape[0]') ?? aperture.location('Shape'), shape);
      gl.uniform1iv(aperture.location('Invert[0]') ?? aperture.location('Invert'), invert);
      aperture.setArray('Slots', slots);
      aperture.setArray('Width', widths);
      aperture.setArray('Twist', twist);
      aperture.setArray('Angle', angle);
      aperture.setInt('IsEffect', isEffect ? 1 : 0);
      aperture.set('Backdrop', isEffect ? clamp01(host('backdrop')) : 0);
      aperture.set('MixAmount', isEffect ? clamp01(host('mix')) : 1);
      aperture.set('LightColour', light[0], light[1], light[2]);
      aperture.set('MetalColour', kMetal[0], kMetal[1], kMetal[2]);
      aperture.set('PlateShade', isEffect ? 0 : clamp01(host('plateShade')));
      aperture.setInt('MirrorForTest', 0);
      aperture.setInt('PremultiplyForTest', 0);
      quad.draw();

      // The page's pass: to the canvas, premultiplied.
      gl.bindFramebuffer(gl.FRAMEBUFFER, null);
      gl.viewport(0, 0, width, height);
      present.use();
      bindTexture(gl, 0, target.texture);
      present.setSampler('Plugin', 0);
      present.setInt('Premultiply', isEffect ? 0 : 1);
      quad.draw();
      bindTexture(gl, 0, null);

      stats = { tps, angle: Array.from(angle), radiusPx };
    },
  };
}

//===========================================================================
// The parameters, in HostOrder(): Aperture, Drive, Plate 1..4, Look.
//===========================================================================

const fmt = (v, d) => Number(v).toFixed(d);
const std = (id, name, group, display, hint, only) => ({ id, name, type: 'standard', group, display, hint, only });
const opt = (id, name, elements, group, hint, only) => ({ id, name, type: 'option', elements, group, hint, only });
const bool = (id, name, group, hint, only) => ({ id, name, type: 'boolean', group, hint, only });

const PARAMS = [
  std('apertureSize', 'Size', 'Aperture', (v) => `${fmt(SizeFromParam(f32(v)), 2)} × half the short side`,
    'The rim’s radius, 0.05 to 1.5 of half the picture’s short side. Past 1 the rim leaves the frame. With Rim at Frame the plates run on past it, and Size is their scale: how far the rings are apart, how tight a spiral winds.'),
  opt('rim', 'Rim', RIM_NAMES, 'Aperture',
    'Frame (the default): no rim, the plates fill the picture to every edge and corner. Disc: the plates are a disc of radius Size, as in v0.1.0.'),
  std('bore', 'Bore', 'Aperture', (v) => `${fmt(BoreFromParam(v), 2)} R`, 'An open hole through every plate at the centre, as a fraction of the rim.'),
  std('centreX', 'Centre X', 'Aperture', (v) => fmt(CentreFromParam(v), 2), 'The aperture’s centre, −1 to 1 of half the width.'),
  std('centreY', 'Centre Y', 'Aperture', (v) => fmt(CentreFromParam(v), 2), 'The aperture’s centre, −1 to 1 of half the height.'),
  opt('combine', 'Combine', COMBINE_NAMES, 'Aperture',
    'Intersect: lit where every plate is open (the lens). Union: where any is. Exclusive: where an odd number are.'),
  std('softness', 'Softness', 'Aperture', (v) => `${fmt(SoftnessFromParam(f32(v)), 1)} px`,
    'Extra blur across every slot edge, 0 to 64 pixels, quadratically. At 0 an edge is exactly a pixel’s box filter.'),
  opt('morph', 'Slot Morph', MORPH_NAMES, 'Aperture',
    'What a Count between two whole numbers draws. Step: the nearest whole count (v0.1.0’s picture). Grow: the slots spread apart and the next one grows in from nothing at the plate’s seam. Blend: a cross-fade between the two whole counts. Rings have no seam, so under Grow they simply tighten.'),

  std('drive', 'Drive', 'Drive', (v) => { const t = DriveFromParam(f32(v)); return t === 0 ? 'stopped' : `${fmt(t, 3)} turns/s`; },
    'The ring’s speed: stopped at the middle, ±2 turns a second at the ends, quadratically so slow drives have room. Every plate turns at its Gear times this.'),
  std('drivePosition', 'Drive Position', 'Drive', (v) => `${fmt(DrivePositionFromParam(v), 3)} turn`,
    'Turn the ring by hand, 0 to 1 turn, on top of the Drive. Each plate turns its Gear times this.'),
];
for (let i = 1; i <= PLATES; ++i) {
  const g = `Plate ${i}`;
  PARAMS.push(
    opt(`p${i}shape`, `${g} Shape`, SHAPE_NAMES, g,
      'Off (not in the stack), Spokes (straight radial slots), Spiral (Archimedean cam slots), Log Spiral (equiangular slots) or Rings (concentric slots that travel outward as the plate turns).'),
    std(`p${i}slots`, `${g} Count`, g, (v) => { const n = SlotsFromParam(f32(v)); return `${fmt(n, 2)} slots`; },
      'How many slots round the plate (or rings across it), 1 to 48. Ramp it with Slot Morph at Grow or Blend for a smooth change; at Step it snaps to the nearest whole count.'),
    std(`p${i}width`, `${g} Width`, g, (v) => `${fmt(100 * WidthFromParam(f32(v)), 0)}% open`, 'Each slot’s open share of its period, 2% to 98%.'),
    std(`p${i}twist`, `${g} Twist`, g, (v) => `${fmt(TwistFromParam(f32(v)), 2)} turns`,
      'A spiral’s twist, −3 to 3 turns: across the radius for Spiral, per doubling of the radius for Log Spiral. No effect on Spokes or Rings.'),
    std(`p${i}gear`, `${g} Gear`, g, (v) => `× ${fmt(GearFromParam(f32(v)), 3)}`, 'The plate’s gear to the drive ring, −4 to 4. 0 holds it still; negative turns it the other way.'),
    std(`p${i}phase`, `${g} Phase`, g, (v) => `${fmt(PhaseFromParam(v), 3)} turn`, 'A fixed rotation of the plate, 0 to 1 turn (for Rings, a shift outward by that share of a ring).'),
    bool(`p${i}invert`, `${g} Invert`, g, 'Swap the plate’s slots and metal.'),
  );
}
PARAMS.push(
  std('lightHue', 'Light Hue', 'Look', (v) => fmt(v, 2), 'The light’s hue, round the wheel from red. Shown only with some Saturation.', 'source'),
  std('lightSat', 'Light Saturation', 'Look', (v) => fmt(v, 2), 'From white light (0) to the full hue (1).', 'source'),
  std('brightness', 'Brightness', 'Look', (v) => fmt(v, 2), 'The light’s level.', 'source'),
  std('plateShade', 'Plate Shade', 'Look', (v) => fmt(v, 2),
    'Show the closed plates as dark anodised metal instead of transparency: 0 is a pure key, 1 the metal fully opaque.', 'source'),
  std('backdrop', 'Backdrop', 'Look', (v) => fmt(v, 2), 'How much of the clip the closed plates let through: 0 is black-transparent, 1 the clip untouched.', 'over'),
  std('mix', 'Mix', 'Look', (v) => fmt(v, 2), 'The whole effect against the clip. At 0 the clip is returned exactly.', 'over'),
);
for (const p of PARAMS) p.default = DEFAULTS[initialVariant][p.id] ?? DEFAULTS[initialVariant === 'over' ? 'source' : 'over'][p.id];

const gear = (r) => ParamFromGear(r);
const twistTo = (t) => ParamFromTwist(t);

let renderer = null;

const mounted = mountDemo({
  name: 'Radial',
  pluginId: 'RI01 · RI02',
  kind: ['source', 'effect'],
  tagline:
    'Slotted plates turning over a light, like the slots of a camera’s aperture ring. Up to four plates — straight spokes, spiral cams, log spirals and rings — each turned by its own gear to one drive ring; light passes only where their slots cross, so the windows slide, spin and bloom as the plates turn against each other. SW Radial is the aperture as light on transparency, a key or a mask for what is under it; SW Radial Over shows your clip only through it.',
  repo: 'https://github.com/stoatworks-labs/radial',
  page: 'https://stoatworks-labs.com/software/radial/',

  blurb:
    'It is Radial’s own aperture pass, ported from the repository to WebGL2 character for character, driven by a JavaScript port of the plugin’s conversions and its plate clock. SW Radial reads no video; SW Radial Over keys a generated clip, or your own.',

  showBackdrop: true,

  variants: {
    label: 'Plugin',
    default: initialVariant,
    options: [
      { id: 'source', name: 'SW Radial (source)', hint: 'RI01, FF_SOURCE: the aperture as light on transparency. Reads no clip.' },
      { id: 'over', name: 'SW Radial Over (effect)', hint: 'RI02, FF_EFFECT: the clip shows only through the aperture.' },
    ],
  },

  sources: ['grid', 'scene', 'spot', 'bars', 'alpha'],

  params: PARAMS,

  presets: {
    'The lens (defaults)': { ...COMMON_DEFAULTS },
    'Three plates': { p2shape: 3, p2twist: twistTo(0.8), p3shape: 4, p3width: ParamFromWidth(0.7) },
    'Exclusive moiré': { p1shape: 0, p3shape: 4, p4shape: 2, combine: 2 },
    'Counter-gears': { p1gear: gear(-1), p2gear: gear(1) },
    'Rings and spokes in Union': { combine: 1, p1shape: 4, p1slots: ParamFromSlots(7), p2shape: 1, p2slots: ParamFromSlots(5), p1width: ParamFromWidth(0.6), p2width: ParamFromWidth(0.6) },
    'Shaded metal': { plateShade: 1, bore: 0.15, softness: 0.3 },
  },

  differences: [
    'The source is premultiplied by the page after the plugin’s pass. The plugin writes straight alpha, which is what Arena reads from a source; the browser’s canvas is premultiplied, so the plugin’s pass draws into an 8-bit buffer as it would into Resolume’s, and one pass of the page’s own multiplies colour by alpha on the way to the screen. Drawn without it, every closed part of the aperture would show as white light. The Over is premultiplied in and out and is shown as it comes.',
    'The CPU half is a PORT, not the plugin’s code: the conversions (Size, Bore, Centre, Softness, Drive, Count, Width, Twist, Gear, Phase), the plate clock (each plate’s own accumulated angle, wrapped every frame, in double as the plugin keeps it), the ring’s manual position through each gear, and the light’s colour. Only a reader checks it against Controls.cpp and Radial.cpp; the repository’s rdtest checks the C++ and has never heard of this page.',
    'The GPU half is not a port: the aperture pass is the plugin’s own GLSL, and demo/tools/check_shaders.py fails if a character of it drifts from source/Shaders.cpp.',
    'The About block is not on the panel.',
    'The clock is the page’s: seconds from frame deltas, capped at a tenth of a second a frame. The plugin’s vote on whether the host sends seconds or milliseconds is not ported. Restart is a clock jump, which the plugin takes as no time passing, so the plates stay where they were; switching the Plugin dropdown is a new instance and starts them again.',
    'Over: the clip is the kit’s generated one (or your own file), not Resolume’s demo footage.',
    'Photosensitivity: few wide slots on a high Gear at a fast Drive turn large areas of the picture on and off quickly enough to flash. At the defaults nothing flashes.',
    'Nothing here is measured. The plugin’s harness holds the open area to its exact integral, each window to a model, the rings, the gears and the clock, each with a negative control — that harness, not this page, is the reason to believe the geometry.',
  ],

  createRenderer: (gl, quad) => {
    renderer = createRenderer(gl, quad);
    return renderer;
  },
});

//---------------------------------------------------------------------------
// Which controls belong to which plugin, and whose defaults are in force
// (conway's arrangement: rows hidden by inline style, found by control id).
//---------------------------------------------------------------------------
if (mounted) {
  const params = mounted.params;
  const embed = query.has('embed') && query.get('embed') !== '0';
  let shownVariant = mounted.state.variant;

  const toQuery = params.toQuery.bind(params);
  params.toQuery = () => {
    const q = toQuery();
    if (mounted.state.variant === 'over') q.set('plugin', 'over');
    return q;
  };

  const show = (node, on) => { if (node) node.style.display = on ? '' : 'none'; };
  const rowOf = (p) => document.getElementById(`p-${p.id}`)?.closest('.prow')
    ?? [...document.querySelectorAll('.prow')].find((row) => row.querySelector('.prow__name')?.textContent === p.name);

  function showForVariant(variant) {
    for (const p of PARAMS) if (p.only) show(rowOf(p), p.only === variant);
    const effect = variant === 'over';
    for (const field of document.querySelectorAll('.transport__field')) {
      if (field.querySelector('.transport__label')?.textContent === 'Clip') show(field, effect);
    }
    show(document.querySelector('.transport__file'), effect);
  }

  document.addEventListener('demo:state', () => {
    const variant = mounted.state.variant;
    if (variant !== shownVariant) {
      shownVariant = variant;
      params.defaults = { ...DEFAULTS[variant] };
      params.reset();
    }
    if (!embed) showForVariant(variant);
  });

  if (!embed) {
    showForVariant(shownVariant);
    const stage = document.querySelector('.stage');
    if (stage) {
      const line = document.createElement('p');
      line.className = 'stage__status';
      line.setAttribute('aria-live', 'off');
      stage.append(line);
      setInterval(() => {
        const s = renderer?.stats;
        if (!s) return;
        line.textContent = `${s.tps === 0 ? 'Ring stopped' : `Ring at ${s.tps.toFixed(3)} turns a second`}`
          + ` · plate angles ${s.angle.map((a) => a.toFixed(3)).join(', ')} turns`
          + ` · rim ${s.radiusPx.toFixed(0)} px`;
      }, 250);
    }
  }
}
