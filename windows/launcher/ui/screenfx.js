// The game picture through WebGL 2, as the phones draw it (App/Emulator/ScreenShaders.metal, ScreenRenderer.swift): a
// look (ORIGINAL, SMOOTH HD, CRT, REMASTER: pokedaisy.exe's LOOK) and, with WEATHER AND LIGHTS, over the field the weather
// the game says, the time of day, a cave's glow and the night's lit doors and windows. makeScreenFx(canvas) gives null
// without WebGL 2 (play.js then draws the frames as they are).
"use strict";

const SCREEN_VS = `#version 300 es
in vec2 pos;
out vec2 vuv;
void main() {
  vuv = vec2((pos.x + 1.0) * 0.5, 1.0 - (pos.y + 1.0) * 0.5);
  gl_Position = vec4(pos, 0.0, 1.0);
}`;

const SCREEN_FS = `#version 300 es
precision highp float;
precision highp int;
uniform sampler2D frame;
// a: texture w, h. b: look, time (s), weather, effects strength. c: night, flash, cave, outdoors. d: grade rgb, lights.
// e: x the core drew the weather's particles.
uniform vec4 ua, ub, uc, ud, ue;
uniform vec4 lights[64];
// VUE 3D (an essay, ScreenShaders.metal's relief_view): the relief (a byte a game pixel), the frame's 0..1 it covers (uf),
// its size and the night (ug: w, h, night); ue.z on.
uniform sampler2D relief;
uniform vec4 uf, ug;
in vec2 vuv;
out vec4 outColor;

vec3 texel(ivec2 p) {
  ivec2 s = ivec2(ua.xy);
  return texelFetch(frame, clamp(p, ivec2(0), s - 1), 0).rgb;
}
bool same(vec3 x, vec3 y) { return distance(x, y) < 0.09; }
float luma(vec3 c) { return dot(c, vec3(0.299, 0.587, 0.114)); }
float hash21(vec2 p) {
  p = fract(p * vec2(123.34, 456.21));
  p += dot(p, p + 45.32);
  return fract(p.x * p.y);
}
float noise2(vec2 p) {
  vec2 i = floor(p), f = fract(p);
  vec2 s = f * f * (3.0 - 2.0 * f);
  float a = hash21(i), b = hash21(i + vec2(1, 0)), c = hash21(i + vec2(0, 1)), d = hash21(i + vec2(1, 1));
  return mix(mix(a, b, s.x), mix(c, d, s.x), s.y);
}
float fbm(vec2 p) {
  float v = 0.0, w = 0.5;
  for (int i = 0; i < 4; i++) { v += w * noise2(p); p *= 2.03; w *= 0.5; }
  return v;
}
vec3 epx(vec2 tp) {
  ivec2 p = ivec2(floor(tp));
  vec2 f = fract(tp);
  vec3 P = texel(p);
  vec3 A = texel(p + ivec2(0, -1)), B = texel(p + ivec2(1, 0));
  vec3 C = texel(p + ivec2(-1, 0)), D = texel(p + ivec2(0, 1));
  bool right = f.x >= 0.5, down = f.y >= 0.5;
  if (!right && !down && same(C, A) && !same(C, D) && !same(A, B)) return A;
  if (right && !down && same(A, B) && !same(A, C) && !same(B, D)) return B;
  if (!right && down && same(D, C) && !same(D, B) && !same(C, A)) return C;
  if (right && down && same(B, D) && !same(B, A) && !same(D, C)) return D;
  return P;
}
vec3 smoothHd(vec2 tp) {
  const float o = 0.22;
  return (epx(tp + vec2(-o, -o)) + epx(tp + vec2(o, -o)) + epx(tp + vec2(-o, o)) + epx(tp + vec2(o, o))) * 0.25;
}
vec3 glow(vec2 uv, vec2 ts, float threshold, bool warmOnly) {
  vec3 sum = vec3(0.0);
  float weight = 0.0;
  for (int i = 0; i < 12; i++) {
    float a = float(i) * 0.5235988;
    for (int r = 1; r <= 2; r++) {
      vec2 off = vec2(cos(a), sin(a)) * float(r) * 2.2 * ts;
      vec3 c = texture(frame, uv + off).rgb;
      float k = smoothstep(threshold, threshold + 0.18, luma(c));
      if (warmOnly) k *= smoothstep(0.02, 0.15, c.r - c.b);
      float w = 1.0 / float(r);
      sum += c * k * w;
      weight += w;
    }
  }
  return sum / weight;
}
float rainLayer(vec2 q, float time, float density, float slant) {
  float acc = 0.0;
  for (int l = 0; l < 3; l++) {
    float scale = 22.0 + float(l) * 16.0, speed = 1.9 + float(l) * 0.6;
    vec2 g = q * vec2(scale, scale * 0.22);
    g.y -= time * speed * scale * 0.22;
    g.x += g.y * slant;
    vec2 id = floor(g), fr = fract(g);
    if (hash21(id + float(l) * 17.0) < density) {
      float x = 0.15 + 0.7 * hash21(id + 3.1);
      float streak = smoothstep(0.07, 0.0, abs(fr.x - x)) * smoothstep(0.0, 0.35, fr.y) * smoothstep(1.0, 0.65, fr.y);
      acc += streak * (0.35 + 0.22 * float(l));
    }
  }
  return acc;
}
float flakes(vec2 q, float time, float density, float fall, float size) {
  float acc = 0.0;
  for (int l = 0; l < 3; l++) {
    float scale = 7.0 + float(l) * 6.0;
    vec2 g = q * scale;
    g.y -= time * (fall + float(l) * fall * 0.45) * scale;
    g.x += sin(time * 0.8 + float(l) * 1.7 + g.y * 0.45) * 0.35;
    vec2 id = floor(g), fr = fract(g);
    if (hash21(id + float(l) * 7.0) < density) {
      vec2 c = vec2(0.25 + 0.5 * hash21(id + 1.3), 0.25 + 0.5 * hash21(id + 2.7));
      float r = size * (1.0 - float(l) * 0.22);
      acc += smoothstep(r, r * 0.25, length(fr - c)) * (0.55 + 0.2 * float(l));
    }
  }
  return acc;
}
vec3 weatherFx(vec3 color, vec2 uv, vec2 q, float time, int weather, float strength, float flash, bool coreDrawn) {
  if (strength <= 0.001) return color;
  vec3 o = color;
  if (weather == 3 || weather == 5 || weather == 13) {
    bool heavy = weather != 3;
    o *= mix(vec3(1.0), vec3(0.80, 0.84, 0.93), heavy ? 1.0 : 0.6);
    float r = coreDrawn ? 0.0 : rainLayer(q, time, heavy ? 0.34 : 0.2, 0.28);
    o += vec3(0.75, 0.82, 0.95) * r * 0.38;
    vec2 g = q * vec2(14.0, 9.0);
    vec2 id = floor(g);
    float phase = fract(time * 1.6 + hash21(id) * 7.0);
    float ring = smoothstep(0.05, 0.0, abs(length(fract(g) - 0.5) - phase * 0.35)) * (1.0 - phase);
    if (!coreDrawn) o += vec3(0.8, 0.85, 1.0) * ring * 0.18 * step(0.6, hash21(id + 9.0)) * smoothstep(0.35, 0.9, uv.y);
    o += vec3(0.9, 0.93, 1.0) * flash * 0.55;
  } else if (weather == 4) {
    o = mix(o, o * vec3(0.92, 0.96, 1.05), 0.6);
    if (!coreDrawn) o += vec3(1.0) * flakes(q, time, 0.42, 0.10, 0.14) * 0.85;
  } else if (weather == 6 || weather == 9) {
    float n = fbm(q * 3.0 + vec2(time * (weather == 9 ? 0.12 : 0.07), time * (weather == 9 ? 0.05 : 0.0)));
    o = mix(o, vec3(0.88, 0.9, 0.93), smoothstep(0.35, 0.85, n) * 0.45);
  } else if (weather == 7) {
    o *= vec3(0.92, 0.89, 0.86);
    o = mix(o, vec3(0.45, 0.43, 0.42), flakes(q, time, 0.30, 0.05, 0.10) * 0.8);
  } else if (weather == 8) {
    if (!coreDrawn) {
      o = mix(o, vec3(0.86, 0.68, 0.42), 0.22);
      float n = fbm(vec2(q.x * 2.0 - time * 1.4, q.y * 9.0));
      o = mix(o, vec3(0.93, 0.78, 0.52), smoothstep(0.45, 0.8, n) * 0.35);
    }
  } else if (weather == 12) {
    vec2 d = uv - vec2(-0.15, -0.25);
    float a = atan(d.y, d.x);
    float rays = pow(0.5 + 0.5 * sin(a * 14.0 + time * 0.25 + noise2(vec2(a * 6.0, time * 0.2)) * 2.0), 6.0);
    float fall = smoothstep(1.4, 0.1, length(d));
    o *= vec3(1.06, 1.02, 0.94);
    o += vec3(1.0, 0.92, 0.7) * rays * fall * 0.16;
  } else if (weather == 10 || weather == 14) {
    o = mix(o, o * vec3(0.75, 0.9, 1.1), 0.6);
    float c = pow(abs(sin(q.x * 9.0 + time * 1.3 + sin(q.y * 7.0 + time)) * sin(q.y * 8.0 - time * 1.1)), 3.0);
    o += vec3(0.5, 0.75, 0.9) * c * 0.12;
  } else if (weather == 11) {
    o *= 0.86;
  } else if (weather >= 0 && weather <= 2) {
    float n = fbm(q * 1.1 + vec2(time * 0.035, time * 0.012));
    float shadow = smoothstep(0.46, 0.74, n) * (weather == 1 ? 0.28 : 0.22);
    o *= (1.0 - shadow) * vec3(1.03, 1.01, 0.97);
  } else {
    return color;
  }
  return mix(color, o, strength);
}
const float RELIEF_TILT = 0.75;
const float RELIEF_NARROW = 0.15;
float reliefAt(vec2 p, vec2 size, out bool sprite) {
  ivec2 q = ivec2(clamp(p, vec2(0.0), size - 1.0));
  float v = texelFetch(relief, q, 0).r * 255.0 + 0.5;
  if (v >= 255.0) { sprite = false; return 0.0; }
  sprite = v >= 128.0;
  return mod(v, 128.0) - 32.5;
}
// The relief's view (ScreenShaders.metal's relief_view): the frame's uv to show, the shade on it.
vec2 reliefView(vec2 uv, out float shade) {
  shade = 1.0;
  vec2 span = uf.zw - uf.xy, size = ug.xy;
  if (span.x <= 0.0 || span.y <= 0.0 || size.x < 1.0) return uv;
  vec2 r = (uv - uf.xy) / span;
  if (r.x < 0.0 || r.y < 0.0 || r.x >= 1.0 || r.y >= 1.0) return uv;
  vec2 p = r * size;
  bool sprite;
  if (texelFetch(relief, ivec2(p), 0).r * 255.0 > 254.5) return uv;
  float cx = size.x * 0.5;
  float s = 1.0 + RELIEF_NARROW * (p.y / size.y - 0.5);
  float wx = cx + (p.x - cx) / s;
  float hitY = p.y, hitH = 0.0;
  bool face = false;
  for (float d = 30.0; d >= -3.0; d -= 1.0) {
    float h = reliefAt(vec2(wx, p.y + d), size, sprite);
    if (h * RELIEF_TILT >= d) { hitY = p.y + d; hitH = h; face = h * RELIEF_TILT - d > 1.5; break; }
  }
  vec2 at = face ? vec2(wx, p.y) : vec2(wx, hitY);
  if (face) shade *= 0.86;
  if (!face) {
    float dark = mix(0.66, 0.88, ug.z);
    for (float t = 1.5; t < 28.0; t += 1.5) {
      float h = reliefAt(vec2(wx, hitY) + vec2(0.55, 0.85) * t, size, sprite);
      if (sprite) h += 14.0;
      if (h > hitH + t * 0.55) { shade *= dark; break; }
    }
  }
  shade *= 0.93 + 0.07 * clamp(hitH / 20.0, 0.0, 1.0);
  return uf.xy + at / size * span;
}

void main() {
  vec2 tex = max(ua.xy, vec2(1.0));
  vec2 uv = vuv;
  float reliefShade = 1.0;
  if (ue.z > 0.5) uv = reliefView(uv, reliefShade);
  vec2 tp = uv * tex;
  vec2 ts = 1.0 / tex;
  int look = int(ub.x + 0.5);
  float time = ub.y;
  int weather = int(ub.z + 0.5);
  float strength = ub.w;
  float night = uc.x, flash = uc.y, cave = uc.z, outdoors = uc.w;
  vec3 color;
  if (look == 1 || look == 4) color = smoothHd(tp);
  else if (ue.y > 0.5 || abs(min(ua.z / tex.x, ua.w / tex.y) - floor(min(ua.z / tex.x, ua.w / tex.y) + 0.5)) > 0.02) {
    // (a 3DS game, at any scale, or any picture shown at an uneven scale - a GBA game's widest ZOOM OUT: "sharp
    // bilinear" - each pixel square, only its edges blended over one screen pixel, none drawn wider than its
    // neighbours as the plain pixels are at an uneven scale)
    float sc = max(1.0, min(ua.z / tex.x, ua.w / tex.y));
    vec2 t = tp - 0.5;
    vec2 fr = clamp((fract(t) - 0.5) * sc + 0.5, 0.0, 1.0);
    color = texture(frame, (floor(t) + fr + 0.5) * ts).rgb;
  } else color = texel(ivec2(floor(tp)));
  vec2 f = fract(tp);
  if (look == 3) {
    float scan = 0.72 + 0.28 * sin(f.y * 3.14159);
    color = color * scan + glow(uv, ts, 0.7, false) * 0.22;
    vec2 v = uv * (1.0 - uv);
    color *= pow(clamp(v.x * v.y * 18.0, 0.0, 1.0), 0.18);
  } else if (look == 4) {
    float l = luma(color);
    color = mix(vec3(l), color, 1.18);
    color = (color - 0.5) * 1.07 + 0.5;
    color += glow(uv, ts, 0.62, false) * 0.28;
    vec2 v = uv * (1.0 - uv);
    color *= mix(0.86, 1.0, clamp(pow(v.x * v.y * 16.0, 0.3), 0.0, 1.0));
  }
  vec3 grade = ud.xyz;
  if (any(lessThan(grade, vec3(0.999)))) {
    float dark = 1.0 - (grade.x + grade.y) * 0.5;
    float l = luma(color);
    color = mix(color, vec3(l), dark * 0.5) * grade;
  }
  if (strength > 0.001) {
    vec2 q = vec2(uv.x * tex.x / tex.y, uv.y);
    color = weatherFx(color, uv, q, time, weather, strength * outdoors, flash, ue.x > 0.5);
    if (night > 0.01) {
      float d = length((uv - 0.5) * vec2(tex.x / tex.y, 1.0));
      float k = night * strength;
      color *= mix(1.0, 0.5, smoothstep(0.2, 0.85, d) * k);
      float pool = smoothstep(0.42, 0.0, d);
      float lit = 1.0 - smoothstep(0.45, 0.8, luma(color)); // what's bright already isn't brightened more
      color = color * (1.0 + pool * k * 0.55 * lit) + vec3(0.24, 0.15, 0.05) * pool * k * 0.5 * lit;
      vec3 g = glow(uv, ts, 0.72, true);
      color += g * vec3(1.0, 0.82, 0.5) * k * 0.45 * lit;
      int count = int(ud.w + 0.5);
      vec2 p = uv * tex;
      float unit = tex.y / 160.0;
      vec3 warm = vec3(1.0, 0.8, 0.45);
      for (int i = 0; i < 32; i++) {
        if (i >= count) break;
        vec4 r = lights[2 * i];
        vec2 lo = r.xy * tex, size = r.zw * tex;
        vec2 mid = lo + size * 0.5;
        float flicker = 0.94 + 0.06 * sin(time * 2.7 + float(i) * 1.7) * sin(time * 1.3 + float(i));
        if (lights[2 * i + 1].x > 0.5) {
          vec2 off = max(abs(p - mid) - size * 0.5, vec2(0.0));
          float outside = length(off) / unit;
          if (outside <= 0.0) {
            float l = luma(texel(ivec2(floor(tp))));
            color = mix(color, vec3(1.0, 0.86, 0.55) * (0.8 + 0.25 * l) * flicker, k * 0.9);
          }
          color += warm * exp(-outside / 5.0) * k * 0.32 * flicker;
        } else {
          vec2 pc = vec2(mid.x, lo.y + size.y * 1.05);
          vec2 e = (p - pc) / (vec2(1.3, 0.75) * size.x);
          float pl = smoothstep(1.0, 0.0, length(e));
          color = color * (1.0 + pl * k * 0.12 * flicker) + vec3(0.9, 0.6, 0.25) * pl * k * 0.2 * flicker;
          vec2 off = max(abs(p - mid) - size * 0.5, vec2(0.0));
          color += vec3(0.9, 0.6, 0.25) * exp(-length(off) / (unit * 3.0)) * k * (length(off) <= 0.0 ? 0.16 : 0.06);
        }
      }
      if (outdoors > 0.5 && weather <= 2) {
        vec2 fq = q * 5.0 + vec2(sin(time * 0.3) * 0.4, time * -0.05);
        vec2 id = floor(fq), fr = fract(fq);
        vec2 c = vec2(0.2 + 0.6 * hash21(id + 4.1), 0.2 + 0.6 * hash21(id + 8.3));
        c += vec2(sin(time * 1.3 + hash21(id) * 6.28), cos(time * 1.1 + hash21(id + 1.0) * 6.28)) * 0.12;
        float blink = 0.5 + 0.5 * sin(time * 2.4 + hash21(id + 2.0) * 6.28);
        float dist = length(fr - c);
        float fly = (smoothstep(0.035, 0.0, dist) + smoothstep(0.09, 0.0, dist) * 0.25) * blink * step(0.86, hash21(id + 5.5));
        color += vec3(0.75, 1.0, 0.4) * fly * k * 0.8;
      }
    }
    if (cave > 0.01) {
      float d = length((uv - 0.5) * vec2(tex.x / tex.y, 1.0));
      color += vec3(0.35, 0.22, 0.08) * smoothstep(0.32, 0.0, d) * cave * 0.35 * strength;
    }
  }
  outColor = vec4(clamp(color * reliefShade, 0.0, 1.0), 1.0);
}`;

// The day's colours by the clock (ScreenRenderer.swift's dayGrade): deep blue at night, pink at dawn, orange at dusk.
function dayGrade(date) {
  const hour = date.getHours() + date.getMinutes() / 60;
  const night = [0.5, 0.56, 0.86], dawn = [0.96, 0.86, 0.86], day = [1, 1, 1], dusk = [1.0, 0.8, 0.66];
  const keys = [[0, night], [4.5, night], [6, dawn], [7.5, day], [16.5, day], [18, dusk], [19.5, night], [24, night]];
  let i = 0;
  while (i < keys.length - 2 && keys[i + 1][0] <= hour) i++;
  const [h0, a] = keys[i], [h1, b] = keys[i + 1];
  const t = h1 > h0 ? (hour - h0) / (h1 - h0) : 0;
  return a.map((v, k) => v + (b[k] - v) * t);
}

function makeScreenFx(canvas) {
  const gl = canvas.getContext("webgl2", { alpha: false, antialias: false, preserveDrawingBuffer: false });
  if (!gl) return null;
  function shader(type, src) {
    const s = gl.createShader(type);
    gl.shaderSource(s, src);
    gl.compileShader(s);
    if (!gl.getShaderParameter(s, gl.COMPILE_STATUS)) { console.warn(gl.getShaderInfoLog(s)); return null; }
    return s;
  }
  const vs = shader(gl.VERTEX_SHADER, SCREEN_VS), fs = shader(gl.FRAGMENT_SHADER, SCREEN_FS);
  if (!vs || !fs) return null;
  const prog = gl.createProgram();
  gl.attachShader(prog, vs);
  gl.attachShader(prog, fs);
  gl.linkProgram(prog);
  if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) { console.warn(gl.getProgramInfoLog(prog)); return null; }
  gl.useProgram(prog);
  const buf = gl.createBuffer();
  gl.bindBuffer(gl.ARRAY_BUFFER, buf);
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
  const loc = gl.getAttribLocation(prog, "pos");
  gl.enableVertexAttribArray(loc);
  gl.vertexAttribPointer(loc, 2, gl.FLOAT, false, 0, 0);
  const tex = gl.createTexture();
  gl.bindTexture(gl.TEXTURE_2D, tex);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  const U = {};
  for (const n of ["frame", "ua", "ub", "uc", "ud", "ue", "lights", "relief", "uf", "ug"]) U[n] = gl.getUniformLocation(prog, n);
  gl.uniform1i(U.frame, 0);
  gl.uniform1i(U.relief, 1);
  // VUE 3D's relief texture (unit 1): a byte a texel, nearest
  const rtex = gl.createTexture();
  gl.activeTexture(gl.TEXTURE1);
  gl.bindTexture(gl.TEXTURE_2D, rtex);
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 1);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.NEAREST);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.R8, 1, 1, 0, gl.RED, gl.UNSIGNED_BYTE, new Uint8Array([255]));
  gl.activeTexture(gl.TEXTURE0);
  let rw = 1, rh = 1;
  const start = performance.now();
  let tw = 0, th = 0, shownWeather = -1, strength = 0, flash = 0, nextFlash = 0, grade = [1, 1, 1];
  const lightData = new Float32Array(64 * 4);
  const LOOKS = [0, 1, 3, 4]; // pokedaisy.exe's LOOK -> the shader's

  // draw: one frame (w x h RGBA bytes), the scene after it (lr_scene's values, lr_lights' 5 floats a light) and the
  // options (look, weatherFx).
  function draw(w, h, rgba, scene, lights, look, effects, relief) {
    // VUE 3D: relief = {w, h, rect: [x0, y0, x1, y1], bytes} or null (flat)
    const reliefOn = !!(relief && relief.w > 0 && relief.h > 0 && relief.bytes.length >= relief.w * relief.h);
    if (reliefOn) {
      gl.activeTexture(gl.TEXTURE1);
      gl.bindTexture(gl.TEXTURE_2D, rtex);
      if (relief.w !== rw || relief.h !== rh) {
        rw = relief.w; rh = relief.h;
        gl.texImage2D(gl.TEXTURE_2D, 0, gl.R8, rw, rh, 0, gl.RED, gl.UNSIGNED_BYTE, relief.bytes);
      } else {
        gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, rw, rh, gl.RED, gl.UNSIGNED_BYTE, relief.bytes);
      }
      gl.activeTexture(gl.TEXTURE0);
    }
    gl.bindTexture(gl.TEXTURE_2D, tex);
    if (w !== tw || h !== th) {
      tw = w; th = h;
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA8, w, h, 0, gl.RGBA, gl.UNSIGNED_BYTE, rgba);
    } else {
      gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, w, h, gl.RGBA, gl.UNSIGNED_BYTE, rgba);
    }
    const now = (performance.now() - start) / 1000;
    const sc = scene.length >= 8 ? scene : null;
    const weatherNow = sc ? sc[0] : -1, mapType = sc ? sc[1] : -1, battle = sc ? sc[2] !== 0 : false;
    const field = sc ? sc[3] !== 0 : false, caveDark = sc ? Math.max(sc[4], 0) : 0;
    const tint = sc ? [sc[5], sc[6], sc[7]] : [256, 256, 256];
    const coreWeather = sc && sc.length > 8 && sc[8] > 0;
    const outdoors = mapType < 0 || [1, 2, 3, 6].includes(mapType);
    const wanted = effects && field && !battle && outdoors && weatherNow >= 0 && weatherNow <= 14 ? weatherNow : -1;
    if (wanted !== shownWeather) {
      strength = Math.max(strength - 0.05, 0);
      if (strength === 0) shownWeather = wanted;
    } else if (wanted >= 0) {
      strength = Math.min(strength + 0.04, 1);
    }
    const lightsOn = effects && field && !battle;
    if ((shownWeather === 5 || shownWeather === 13) && strength > 0.5 && now >= nextFlash) {
      flash = 1;
      nextFlash = now + 4 + Math.random() * 7;
    }
    flash = Math.max(flash - 0.07, 0);
    const coreTinted = tint[0] !== 256 || tint[1] !== 256 || tint[2] !== 256;
    const target = effects && !coreTinted && outdoors && field && !battle ? dayGrade(new Date()) : [1, 1, 1];
    grade = grade.map((v, i) => v + (target[i] - v) * 0.03);
    const ownNight = Math.max(0, Math.min(1, (1 - (grade[0] + grade[1]) / 2) / 0.45));
    const coreNight = Math.max(0, Math.min(1, (1 - (tint[0] + tint[1]) / 512) / 0.45));
    const night = outdoors ? Math.max(coreNight, ownNight) : 0;
    const cave = Math.min(caveDark, 4) / 4;
    const ls = lightsOn ? 1 : 0;
    let count = 0;
    lightData.fill(0);
    if (night > 0.01 && lightsOn) {
      for (let i = 0; i + 4 < lights.length && count < 32; i += 5, count++) {
        lightData.set([lights[i], lights[i + 1], lights[i + 2], lights[i + 3]], count * 8);
        lightData[count * 8 + 4] = lights[i + 4];
      }
    }
    gl.viewport(0, 0, canvas.width, canvas.height);
    gl.uniform4f(U.ua, w, h, canvas.width, canvas.height);
    gl.uniform4f(U.ub, LOOKS[look] ?? 0, now, Math.max(shownWeather, 0),
      shownWeather >= 0 ? strength : (lightsOn && (night > 0.01 || cave > 0) ? 1 : 0));
    gl.uniform4f(U.uc, night * ls, flash * strength, cave * ls, outdoors ? 1 : 0);
    gl.uniform4f(U.ud, grade[0], grade[1], grade[2], count);
    gl.uniform4f(U.ue, coreWeather ? 1 : 0, api.sharp ? 1 : 0, reliefOn ? 1 : 0, 0);
    if (reliefOn) {
      gl.uniform4f(U.uf, relief.rect[0], relief.rect[1], relief.rect[2], relief.rect[3]);
      gl.uniform4f(U.ug, relief.w, relief.h, night, 0);
    }
    gl.uniform4fv(U.lights, lightData);
    gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  }
  const api = { draw, gl, sharp: false }; // sharp: a 3DS game's picture (play.js)
  return api;
}
