// The welcome's light: one SkSL runtime shader, drawn over the whole display
// by the stage and rasterised by the GPU like any other UI paint
// (cc::PaintShader::MakeSkSLCommand, as Glic's animated border does).
//
// It is a single continuous material. A point of light stretches into a
// filament, the filament branches into twisting glass ribbons, the space
// between them opens into holographic silk, and the silk condenses into the
// welcome card. The same field then lives inside the card: night silk or day
// glass, tinted by the chosen theme, changing with a ripple from the control
// that changed it, and finally handing over to the browser window.
//
// Everything the stage animates is a uniform; the shader holds no state and
// draws a complete frame for any set of values, so reduced motion, skipping
// and interruption are just different uniform values. The source is trusted
// (it is part of the binary) and takes no input other than these numbers.

#ifndef CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WELCOME_SHADER_H_
#define CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WELCOME_SHADER_H_

namespace mori::welcome {

inline constexpr char kLightShader[] = R"SKSL(
// ---- Uniforms (DIP coordinates; y down) -----------------------------------
uniform float2 u_res;      // Stage size.
uniform float u_scale;     // Device pixels per DIP (for dithering only).
uniform float u_time;      // Seconds; the material's slow flow.
uniform float u_dim;       // 0..1 Darkening laid over the desktop.
uniform float u_spark;     // 0..1 A point of light is born at the centre.
uniform float u_line;      // 0..1 It stretches into a horizontal filament.
uniform float u_branch;    // 0..1 The filament branches into glass ribbons.
uniform float u_flood;     // 0..1 Silk opens up and down from the filament.
uniform float u_card;      // 0..1 The silk condenses into the card.
uniform float4 u_rect;     // Card: x, y, width, height.
uniform float u_radius;    // Card corner radius.
uniform float u_glow;      // 0..1 Light the card spills onto the desktop.
uniform float2 u_pointer;  // Pointer position; the light leans toward it.
uniform float u_day_a;     // Material before / after a ripple:
uniform float u_day_b;     //   0 night silk, 1 day glass.
uniform float4 u_ripple;   // x, y, radius, ring brightness.
uniform float4 u_a0;       // Iridescent palette before the ripple...
uniform float4 u_a1;
uniform float4 u_a2;
uniform float4 u_a3;
uniform float4 u_b0;       // ...and after it.
uniform float4 u_b1;
uniform float4 u_b2;
uniform float4 u_b3;
uniform float u_motif;     // Art inside the card: 0 ribbons .. 4 one line.
uniform float2 u_focus;    // A point the art reaches toward (DIP).
uniform float u_exit;      // 0..1 The overlay hands over and disappears.

const float kTau = 6.2831853;

float Hash(float2 p) {
  return fract(sin(dot(p, float2(12.9898, 78.233))) * 43758.5453);
}

float RoundBox(float2 p, float2 half_size, float r) {
  float2 q = abs(p) - half_size + r;
  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

// A cyclic four-stop palette: the colours of a thin film as it tilts.
float3 Film(float t, float3 c0, float3 c1, float3 c2, float3 c3) {
  float x = fract(t) * 4.0;
  float f = smoothstep(0.0, 1.0, fract(x));
  if (x < 1.0) {
    return mix(c0, c1, f);
  }
  if (x < 2.0) {
    return mix(c1, c2, f);
  }
  if (x < 3.0) {
    return mix(c2, c3, f);
  }
  return mix(c3, c0, f);
}

// A pure spectral hue for 0..1 (blue through red), as glass disperses it.
float3 Spectrum(float x) {
  x = clamp(x, 0.0, 1.0) * 0.82 + 0.02;
  float3 c = float3(abs(x * 6.0 - 3.0) - 1.0, 2.0 - abs(x * 6.0 - 2.0),
                    2.0 - abs(x * 6.0 - 4.0));
  return clamp(c, 0.0, 1.0).bgr;
}

// ---- Night: holographic silk ----------------------------------------------
//
// Draped satin. The folds are a height field; the colour comes from the
// direction each fold faces (a procedural "matcap"): a dark teal-navy cloth
// with three soft lights in it. Within each light the film's colours run in
// rings around the brightest point, as they do on oil or on coated silk.

// The cloth's height and its gradient together (x: height, yz: d/dq), so
// lighting needs one evaluation rather than three.
float3 SilkHeight(float2 q, float t) {
  // q.x runs across the folds, q.y along them.
  float w1 = 0.85 * q.y + 0.15 * t;
  float w2 = 2.3 * q.y - 0.21 * t;
  float a = q.x + 0.28 * sin(w1) + 0.09 * sin(w2);
  float da = 0.238 * cos(w1) + 0.207 * cos(w2);  // da/dq.y; da/dq.x = 1.
  float v = 0.55 * q.y + 0.10 * t;
  float u1 = 1.70 * a + 0.40 * sin(v);
  float u2 = 3.15 * a + 0.30 * q.y + 0.22 * t + 1.3;
  float u3 = 6.30 * a - 0.40 * q.y - 0.31 * t;
  float u4 = 1.25 * q.y + 0.30 * q.x - 0.12 * t;
  float c1 = 0.72 * cos(u1);
  float c2 = 0.30 * cos(u2);
  float c3 = 0.09 * cos(u3);
  float c4 = 0.20 * cos(u4);
  float h = 0.72 * sin(u1) + 0.30 * sin(u2) + 0.09 * sin(u3) + 0.20 * sin(u4);
  float dx = 1.70 * c1 + 3.15 * c2 + 6.30 * c3 + 0.30 * c4;
  float dy = c1 * (1.70 * da + 0.22 * cos(v)) + c2 * (3.15 * da + 0.30) +
             c3 * (6.30 * da - 0.40) + 1.25 * c4;
  return float3(h, dx, dy);
}

float3 Lobe(float2 nn, float2 dir, float spread, float phase, float rings,
            float3 c0, float3 c1, float3 c2, float3 c3) {
  float2 d = nn - dir;
  float r2 = dot(d, d);
  float a = exp(-r2 / spread);
  float3 film = Film(phase + rings * sqrt(r2), c0, c1, c2, c3);
  return film * a;
}

float3 Silk(float2 p, float t, float2 lean,
            float3 c0, float3 c1, float3 c2, float3 c3) {
  // Folds lie about 25 degrees below the horizontal, as draped cloth does.
  float2 q = float2(-0.42 * p.x + 0.91 * p.y, 0.91 * p.x + 0.42 * p.y) * 1.60;
  float3 hg = SilkHeight(q, t);
  float h = hg.x;
  float2 gq = hg.yz;
  // Back to screen orientation (the transpose of the rotation above).
  float2 g = float2(-0.42 * gq.x + 0.91 * gq.y, 0.91 * gq.x + 0.42 * gq.y) * 1.60;
  float3 n = normalize(float3(-0.36 * g, 1.0));
  float2 nn = n.xy + lean;

  float3 key = normalize(float3(0.20, -0.50, 0.75));
  float diff = max(dot(n, key), 0.0);
  float cavity = smoothstep(-1.0, 0.9, h);
  float3 deep = mix(float3(0.005, 0.010, 0.030), float3(0.020, 0.090, 0.150), cavity);
  float3 col = deep * (0.25 + 1.25 * diff * diff);
  col *= 0.80 + 0.30 * smoothstep(-0.7, 0.5, -p.y + 0.25 * sin(0.7 * p.x + 0.1 * t));

  // The film's colours wander slowly across the cloth.
  float drift = 0.015 * t + 0.16 * sin(0.65 * p.x + 0.45 * p.y + 0.05 * t);
  // Key light: a gold core whose rings run through magenta to violet.
  col += 1.20 * Lobe(nn, float2(0.16, -0.42), 0.020, 0.00 + drift, 1.05, c0, c1, c2, c3);
  // Fill from below: teal turning violet.
  col += 0.85 * Lobe(nn, float2(-0.20, 0.40), 0.020, 0.80 + drift, -0.95, c0, c1, c2, c3);
  // A cool side light.
  col += 0.45 * Lobe(nn, float2(0.46, 0.04), 0.030, 0.62 + drift, 0.80, c0, c1, c2, c3);
  float2 dk = nn - float2(0.15, -0.40);
  col += float3(1.0, 0.96, 0.90) * exp(-dot(dk, dk) / 0.0018) * 0.70;
  return col;
}

// ---- Day: pale glass ground ------------------------------------------------

float3 DayGround(float2 p, float t, float3 c0, float3 c1, float3 c2, float3 c3) {
  float g = 0.5 + 0.5 * sin(1.1 * p.x - 0.7 * p.y + 0.05 * t);
  float3 col = mix(float3(0.865, 0.862, 0.905), float3(0.955, 0.952, 0.975), g);
  col -= 0.06 * dot(p, p) * float3(1.0, 1.0, 0.94);
  col += 0.030 * (Film(0.15 * p.x - 0.1 * p.y + 0.02 * t, c0, c1, c2, c3) - 0.5);
  return col;
}

// ---- Glass ribbons ----------------------------------------------------------

// Centre line of ribbon `i` at `x`, and its slope; `amp` 0 folds every ribbon
// onto the filament (y = 0).
float RibbonY(float x, float i, float t, float amp, out float slope) {
  float f1 = 1.45 + 0.33 * i;
  float f2 = 2.90 + 0.47 * i;
  float ph = 1.9 * i;
  float s = 0.20 + 0.05 * i;
  float a1 = amp * (0.16 + 0.05 * sin(2.3 * i));
  float a2 = amp * 0.050;
  float u1 = f1 * x + ph + s * t;
  float u2 = f2 * x - 0.7 * ph - 1.3 * s * t;
  slope = a1 * f1 * cos(u1) + a2 * f2 * cos(u2);
  return a1 * sin(u1) + a2 * sin(u2) + amp * (i - 2.0) * 0.045;
}

// Clear glass ribbons over `ground`. On a dark ground (`night` 1) their
// edges carry light; on a pale one they read as clear glass with dark,
// dispersed edges. Where a ribbon turns edge-on a glint crosses it. `reach`
// is how far from x = 0 the ribbons exist yet (their tips grow outward).
float3 Ribbons(float2 p, float3 ground, float t, float amp, float width,
               float px, float night, float reach, float strength,
               float3 c0, float3 c1, float3 c2, float3 c3) {
  float3 col = ground;
  float tip = smoothstep(reach, reach - 0.10, abs(p.x));
  if (tip <= 0.0 || strength <= 0.0) {
    return col;
  }
  float s = strength * tip;
  for (int k = 0; k < 4; k++) {
    float i = float(k);
    float slope;
    float y = RibbonY(p.x, i, t, amp, slope);
    float d = (p.y - y) / sqrt(1.0 + slope * slope);
    float twist = 2.5 * p.x + 2.1 * i + 0.31 * t;
    float tw = cos(twist);
    float w = width * (1.0 - 0.22 * i);
    // A smooth |tw|: the ribbon narrows as it turns edge-on without a kink.
    float atw = sqrt(tw * tw + 0.004);
    float hw = w * (0.12 + 0.88 * atw) + 0.7 * px;
    float e = (hw - abs(d)) / px;  // DIP inside the nearest edge (<0 outside).
    if (e > -30.0) {
      float inside = clamp(e + 0.5, 0.0, 1.0);
      float edge_on = 1.0 - atw;
      float u = d / max(hw, 1e-5);
      // Across the face, reflected light slides as the ribbon turns.
      float slide = 0.5 + 0.5 * sin(twist + 1.9 * u * sign(tw + 1e-4));
      float3 film = Film(0.28 * u + 0.45 * tw + 0.17 * i + 0.04 * t, c0, c1, c2, c3);
      // Each edge is thick glass: light gathers in it, and its colours
      // separate a little.
      float3 rim = float3(exp(-max(e - 0.4, 0.0) / 2.6), exp(-max(e - 1.0, 0.0) / 2.6),
                          exp(-max(e - 1.6, 0.0) / 2.6)) * inside;
      float line = exp(-abs(e - 1.0) * 0.9) * inside;
      float glint = exp(-tw * tw / 0.020) * inside;
      float outer = exp(-max(-e, 0.0) * 0.12) * (1.0 - inside);
      float face = inside * (0.05 + 0.20 * edge_on) * slide;

      float3 lit = rim * mix(float3(0.55), film * 1.3, 0.45) * (0.85 + 0.6 * edge_on) +
                   line * 0.55 + film * face +
                   mix(float3(1.0), film, 0.35) * glint * 0.50 + film * outer * 0.05;
      float3 on_night = col * mix(1.0, 0.82, inside) + lit +
                        Spectrum((e - 0.4) / 4.0) * exp(-abs(e - 2.2) * 0.8) * inside * 0.22;

      // Day: clear glass on a pale ground. The face is a hair darker and
      // faintly coloured as it turns; each edge is a dark refracting line,
      // then a band where the light separates into its colours, then a white
      // catchlight; the ribbon lays a soft shadow beside itself.
      float3 on_day = mix(col, col * 0.935 + film * 0.05, inside * (0.35 + 0.65 * edge_on));
      float dark = exp(-abs(e - 0.4) * 1.25);
      on_day -= dark * (0.70 + 0.25 * edge_on) * float3(0.93, 0.94, 1.0);
      float band = exp(-abs(e - 2.4) * 0.55) * inside;
      float3 spectral = Spectrum((e - 0.6) / 4.0 + 0.08 * i);
      on_day *= mix(float3(1.0), 0.55 + 0.45 * spectral, band * (0.55 + 0.35 * edge_on));
      on_day += spectral * band * 0.10;
      on_day += film * exp(-abs(e - 6.0) * 0.30) * 0.10 * inside;
      on_day += float3(1.0) * (exp(-abs(e - 4.6) * 0.65) * 0.18 * inside + glint * 0.40 +
                               face * 0.25);
      on_day -= outer * 0.11 * float3(0.96, 0.96, 1.0);
      on_day = max(on_day, float3(0.0));

      col = mix(col, mix(on_day, on_night, night), s);
    }
  }
  return col;
}

// ---- Composition -------------------------------------------------------------

half4 main(float2 coord) {
  float px = 1.0 / u_res.y;
  float2 p = (coord - 0.5 * u_res) * px;
  float t = u_time;

  // A change (theme, appearance) spreads from the control that made it.
  float rd = distance(coord, u_ripple.xy);
  float k = 1.0 - smoothstep(u_ripple.z - 90.0, u_ripple.z, rd);
  float3 c0 = mix(u_a0.rgb, u_b0.rgb, k);
  float3 c1 = mix(u_a1.rgb, u_b1.rgb, k);
  float3 c2 = mix(u_a2.rgb, u_b2.rgb, k);
  float3 c3 = mix(u_a3.rgb, u_b3.rgb, k);
  float day = mix(u_day_a, u_day_b, k);
  float night = 1.0 - day;

  // The card condenses from the whole stage.
  float ce = u_card;
  float2 card_c = mix(0.5 * u_res, u_rect.xy + 0.5 * u_rect.zw, ce);
  float2 card_h = mix(0.5 * u_res + 90.0, 0.5 * u_rect.zw, ce);
  float card_r = mix(0.0, u_radius, ce);
  float sd = RoundBox(coord - card_c, card_h, card_r);
  float in_card = 1.0 - smoothstep(-0.6, 0.6, sd);

  // Silk opens up and down from the filament, along a living edge.
  float edge_wave = 0.022 * sin(8.0 * p.x + 1.3 * t) + 0.011 * sin(21.0 * p.x - 2.1 * t);
  float open = u_flood * 0.98 - 0.05;
  float wave = edge_wave * (1.0 - u_flood);
  float flood = 1.0 - smoothstep(open - 0.09, open, abs(p.y) + wave);
  flood *= smoothstep(0.0, 0.02, u_flood);
  float matter = flood * in_card;

  float3 col = float3(0.0);
  // The desktop darkens; once the card has formed, less so at its centre.
  float vignette = smoothstep(0.15, 1.05, length((coord - card_c) / u_res.y));
  float alpha = u_dim * mix(1.0, 0.72 + 0.40 * vignette, ce);
  // By day the veil over the desktop is pale glass rather than shade.
  col = float3(0.905, 0.905, 0.940) * alpha * day * 0.80 * ce;

  // The material itself, where it exists.
  // The light leans a little toward the pointer, measured from the card.
  float2 lean = (u_pointer - card_c) / max(u_rect.w, 1.0) * 0.06;
  // The cloth is gathered into the card: its frame shrinks with it.
  float2 sp = mix(p, (coord - card_c) / max(u_rect.w, 1.0) * 1.05 + float2(0.10, -0.06), ce);
  // Under the words the scrim hides all but a breath of the silk: a quiet
  // stand-in costs a fraction of the cloth there.
  float hidden = ce * smoothstep(u_rect.x + 0.31 * u_rect.z, u_rect.x + 0.24 * u_rect.z,
                                 coord.x);
  if (matter > 0.0 && hidden > 0.995 && day < 0.002) {
    float3 quiet = mix(float3(0.010, 0.030, 0.060), c2 * 0.10,
                       0.5 + 0.5 * sin(2.0 * sp.y - 1.3 * sp.x + 0.1 * t));
    col = mix(col, quiet, matter);
    alpha = mix(alpha, 1.0, matter);
  } else if (matter > 0.0) {
    float3 mat;
    if (day < 0.002) {
      mat = Silk(sp, t, lean, c0, c1, c2, c3);
    } else if (day > 0.998) {
      mat = DayGround(sp, t, c0, c1, c2, c3);
    } else {
      mat = mix(Silk(sp, t, lean, c0, c1, c2, c3), DayGround(sp, t, c0, c1, c2, c3), day);
    }
    col = mix(col, mat, matter);
    alpha = mix(alpha, 1.0, matter);
  }

  // The ribbons' frame moves from the display into the card's art area.
  float2 art_c = u_rect.xy + float2(0.72 * u_rect.z, 0.50 * u_rect.w);
  float2 card_p = (coord - art_c) / max(u_rect.w, 1.0);
  float2 rp = mix(p, card_p * 0.95, ce);
  float rpx = mix(px, 1.0 / max(u_rect.w, 1.0), ce);
  float art = mix(1.0, in_card * smoothstep(u_rect.x + 0.40 * u_rect.z,
                                            u_rect.x + 0.66 * u_rect.z, coord.x), ce);

  // Motif weights inside the card: ribbons, calmer, none, few, one line.
  float m_ribbons = clamp(1.0 - abs(u_motif - 0.0), 0.0, 1.0) +
                    0.60 * clamp(1.0 - abs(u_motif - 1.0), 0.0, 1.0) +
                    0.25 * clamp(1.0 - abs(u_motif - 3.0), 0.0, 1.0) +
                    0.90 * clamp(1.0 - abs(u_motif - 4.0), 0.0, 1.0);
  float ribbon_strength = mix(1.0 - 0.45 * u_flood, m_ribbons, ce) * art;
  float amp = u_branch * (1.0 - clamp(u_motif - 3.0, 0.0, 1.0) * ce);
  float width = u_branch * mix(0.050, 0.075, ce) * mix(1.0, 0.25, clamp(u_motif - 3.0, 0.0, 1.0) * ce);
  float reach = mix(u_line * (0.5 * u_res.x * px + 0.12), 2.0, ce);
  float on_dark = mix(1.0, night, max(matter, ce));
  float3 under = col;
  col = Ribbons(rp, under, t, amp, width, rpx, on_dark, reach, ribbon_strength,
                c0, c1, c2, c3);
  alpha = max(alpha, clamp(max(col.r - under.r, max(col.g - under.g, col.b - under.b)), 0.0, 1.0));

  // The spark, and the light running along the filament as it grows.
  float spark = u_spark * (1.0 - 0.80 * u_branch) * (1.0 - u_flood);
  if (spark > 0.0) {
    float r2 = dot(p, p);
    float core = exp(-r2 / (0.00003 + 0.00025 * u_spark));
    float bloom = exp(-r2 / 0.006) * 0.28;
    float streak = exp(-abs(p.y) / (0.0009 + 0.0009 * u_spark)) *
                   exp(-abs(p.x) / (0.04 + 0.42 * u_line)) * 0.85;
    float3 tint = mix(float3(1.0), Film(0.08 * t + 0.4 * p.x, c0, c1, c2, c3), 0.35);
    float3 glow = tint * (core * 1.4 + bloom + streak) * spark;
    col += glow;
    alpha = max(alpha, clamp(max(glow.r, max(glow.g, glow.b)), 0.0, 1.0));
  }
  // The opening edge of the silk carries a dispersed bright seam.
  if (u_flood > 0.0 && u_flood < 1.0 && ce < 0.5) {
    float seam_d = abs(p.y) + wave - open + 0.045;
    float3 seam = float3(exp(-pow((seam_d + 0.004) / 0.008, 2.0)),
                         exp(-pow(seam_d / 0.008, 2.0)),
                         exp(-pow((seam_d - 0.004) / 0.008, 2.0)));
    float3 seam_col = mix(seam, seam * Film(0.6 * p.x + 0.05 * t, c0, c1, c2, c3), 0.5) *
                      (1.0 - u_flood) * 1.4;
    col += seam_col;
    alpha = max(alpha, clamp(max(seam_col.r, max(seam_col.g, seam_col.b)), 0.0, 1.0));
  }

  if (ce > 0.0) {
    // Inside: a quiet column for the words.
    float lx = u_rect.x;
    float scrim = smoothstep(lx + 0.66 * u_rect.z, lx + 0.28 * u_rect.z, coord.x) * ce * in_card;
    float3 ink = float3(0.016, 0.024, 0.052);
    float3 paper = float3(0.972, 0.970, 0.982);
    col = mix(col, mix(ink, paper, day), scrim * mix(0.92, 0.88, day));

    // Bringing things in: a thread of light runs from the chosen source
    // into the art, with light travelling along it into a node.
    float wb = clamp(1.0 - abs(u_motif - 3.0), 0.0, 1.0) * ce;
    if (wb > 0.0 && u_focus.x > 0.0) {
      float2 fa = u_focus;
      float2 fb = u_rect.xy + float2(0.74 * u_rect.z, 0.50 * u_rect.w);
      float span = max(fb.x - fa.x, 1.0);
      float s = clamp((coord.x - fa.x) / span, 0.0, 1.0);
      float ty = mix(fa.y, fb.y, s * s * (3.0 - 2.0 * s));
      float slope = (fb.y - fa.y) * 6.0 * s * (1.0 - s) / span;
      float dd = abs(coord.y - ty) / sqrt(1.0 + slope * slope);
      float within = smoothstep(fa.x - 2.0, fa.x + 18.0, coord.x) * step(coord.x, fb.x);
      float core = exp(-dd * dd / 1.6) * 1.35;
      float halo = exp(-dd / 12.0) * 0.42;
      float pulse = 0.30 + 0.70 * pow(0.5 + 0.5 * sin(kTau * (s * 2.4 - t * 0.6)), 8.0);
      float3 thread = mix(float3(1.0), Film(s * 0.8 + 0.05 * t, c0, c1, c2, c3), 0.55);
      float2 dn = coord - fb;
      float node = exp(-dot(dn, dn) / 240.0) * 1.1 + exp(-length(dn) / 46.0) * 0.30;
      float3 add = thread * ((core + halo) * pulse * within + node) * wb;
      col += add * (1.0 - 0.55 * day);
      col -= day * core * within * 0.22 * wb;
    }

    // The edge of the card is glass: a fine dispersed rim, brightest where
    // the light falls.
    float2 rel = (coord - card_c) / max(card_h, float2(1.0));
    float lit_side = 0.40 + 0.60 * max(dot(normalize(rel + 1e-4), normalize(float2(-0.6, -0.8))), 0.0);
    float3 rim = float3(exp(-pow(sd + 1.5, 2.0) / 0.8), exp(-pow(sd + 0.9, 2.0) / 0.8),
                        exp(-pow(sd + 0.3, 2.0) / 0.8));
    float3 rim_film = Film(atan(rel.y, rel.x) / kTau + 0.04 * t, c0, c1, c2, c3);
    float3 rim_col = mix(rim, rim * rim_film * 1.5, 0.6) * lit_side * ce;
    col += rim_col * mix(0.70, 0.45, day);
    col -= day * exp(-pow(sd + 0.3, 2.0) / 0.45) * 0.20 * ce;
    float sheen = exp(-max(-sd, 0.0) / 2.5) * in_card * 0.10 * ce * lit_side;
    col += sheen * mix(float3(1.0), rim_film, 0.4);

    // Outside: a soft shadow under the card and a faint spill of its light.
    // Both fade out before the stage's edge, whatever its size.
    float edge = min(min(coord.x, u_res.x - coord.x), min(coord.y, u_res.y - coord.y));
    float outside = (1.0 - in_card) * smoothstep(0.0, 70.0, edge);
    float sd_shadow = RoundBox(coord - card_c - float2(0.0, 30.0), card_h - 10.0, card_r);
    float shadow = exp(-max(sd_shadow, 0.0) / 46.0) * 0.50 * ce * outside;
    float halo = exp(-max(sd, 0.0) / 70.0) * u_glow * outside;
    float3 halo_col = Film(atan(rel.y, rel.x) / kTau + 0.25, c0, c1, c2, c3);
    float3 spill = halo_col * halo * mix(0.22, 0.14, day);
    col = col * (1.0 - shadow) + spill;
    alpha = clamp(alpha + shadow * (1.0 - alpha), 0.0, 1.0);
  }

  // The bright ring at the front of a ripple.
  if (u_ripple.w > 0.0) {
    float rr = (rd - u_ripple.z + 40.0) / 30.0;
    float3 ring = float3(exp(-pow(rr + 0.25, 2.0)), exp(-rr * rr), exp(-pow(rr - 0.25, 2.0)));
    float3 ring_col = mix(ring, ring * Film(rd / 900.0 + 0.1 * t, c0, c1, c2, c3), 0.6) *
                      u_ripple.w * mix(0.85, 0.45, day) * max(matter, 0.0);
    col += ring_col;
  }

  // Dither the dark gradients so they never band.
  col += (Hash(floor(coord * u_scale)) - 0.5) / 255.0;

  // Premultiplied output; the hand-over fades everything at once.
  float fade = 1.0 - u_exit;
  col = clamp(col, 0.0, 1.0);
  alpha = clamp(max(alpha, max(col.r, max(col.g, col.b))), 0.0, 1.0);
  return half4(half3(col * fade), half(alpha * fade));
}
)SKSL";

}  // namespace mori::welcome

#endif  // CHROME_BROWSER_UI_VIEWS_RAMOSUS_RAMOSUS_WELCOME_SHADER_H_
