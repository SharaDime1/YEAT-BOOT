#include "gui_internal.h"
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

#define CHAIN L"\\EFI\\visor\\yeat\\chain\\"
#include "chain_layout.h"

#include "reference_layout.h"
#include "reference_scene.h"
#define W 1920
#define H 1080
#define FP 65536
#define SUB 256 /* translation units per pixel */
typedef struct {
  UINT16 first, end;
} span_t;
typedef struct {
  int x, y, roll, scale, light;
} pose_t;
typedef struct {
  gui_state_t *g;
  icon_t *im[NPARTS];
  span_t *rows[NPARTS];
  UINT32 *canvas, *snapshot;
  gui_rect_t view, dirty;
  int *sag;
  UINT16 *link_next;
  int columns;
  ref_scene ref;
  pose_t pose[NPARTS];
  UINTN bytes;
} scene_t;
static const int pendants[] = {RED, GREEN};
static const int anchor_x[] = {847, 1030}, anchor_y[] = {748, 789};


static int smooth(INT64 t) {
  if (t <= 0)
    return 0;
  if (t >= 1000)
    return 1000;
  return (INTN)t * t * (3000 - 2 * t) / 1000000;
}
// Smooth periodic oscillator, in thousandths, beginning at the zero crossing.
static int wave(UINT64 us, UINTN period) {
  UINTN t = (us + period / 4) % period;
  int v = 2000 * t / period;
  return 2 * smooth(v > 1000 ? 2000 - v : v) - 1000;
}
static UINT32 blend(UINT32 a, UINT32 b, int k) {
  UINT32 rb =
      (((a & 0xff00ff) * (256 - k) + (b & 0xff00ff) * k) >> 8) & 0xff00ff;
  return rb | ((((a & 0xff00) * (256 - k) + (b & 0xff00) * k) >> 8) & 0xff00);
}
static void menu(scene_t *s, int choice) {
  gui_state_t *g = s->g;
  gui_rect_t v = s->view;
  SetMem(g->backbuffer, g->screen_width * g->screen_height * 4, 0);
  for (INTN y = 0; y < v.h; y++) {
    UINT32 *out = g->backbuffer + (v.y + y) * g->screen_width + v.x;
    UINT32 *row = g->background->pixels +
                  (y * g->background->height / v.h) * g->background->width;
    if (v.w == (INTN)g->background->width)
      CopyMem(out, row, v.w * 4);
    else
      for (INTN x = 0; x < v.w; x++)
        out[x] = row[x * g->background->width / v.w];
  }
  for (int i = 0; i < 2; i++)
    draw_text_px(g, i ? L"RECOVERY" : L"ALBUMS", v.x + 200 * v.w / W,
                 v.y + (455 + 100 * i) * v.h / H,
                 i == choice ? COLOR_WHITE : COLOR_GRAY, v.h * 56 / H);
}

// Round each colour channel after division by 255 (two independent lanes).
static UINT32 weighted(UINT32 c, UINT32 k) {
  UINT32 rb = (c & 0xff00ff) * k + 0x800080;
  UINT32 g = ((c >> 8) & 255) * k + 128;
  return (((rb + ((rb >> 8) & 0xff00ff)) >> 8) & 0xff00ff) |
         ((g + (g >> 8)) & 0xff00);
}

// Register premultiplied edge colours against the photographed layer beneath
// them. This preserves Pillow's single-rounding composite at neutral and keeps
// the texture valid for bilinear filtering at every fractional displacement.
static void register_edges(scene_t *s) {
  UINT32 *plate = s->canvas;
  CopyMem(plate,s->im[WALL]->pixels,W*H*4);
  for (int i=TORSO;i<NPARTS;i++) {
    icon_t *im=s->im[i];
    gui_rect_t b=parts[i].box;
    for(int y=0;y<b.h;y++) for(int x=0;x<b.w;x++) {
      UINT32 *src=im->pixels+y*b.w+x, c=*src;
      UINT32 *dst=plate+(b.y+y)*W+b.x+x, a=c>>24;
      if(!a) { *src=0; continue; }
      UINT32 result=c & 0xffffff;
      if(a!=255) {
        result=0;
        for(int shift=0;shift<24;shift+=8) {
          UINT32 v=((((c>>shift)&255)*a + ((*dst>>shift)&255)*(255-a)+127)/255);
          result|=v<<shift;
        }
        *src=(a<<24)|(result-weighted(*dst,255-a));
      }
      if(i<LIDS1) *dst=result;
    }
  }
}

static int load(scene_t *s) {
  gui_state_t *g = s->g;
  INTN w = g->screen_width, h = g->screen_height;
  if (w * 9 > h * 16)
    w = h * 16 / 9;
  else
    h = w * 9 / 16;
  s->view =
      (gui_rect_t){(g->screen_width - w) / 2, (g->screen_height - h) / 2, w, h};
  s->ref.tex[0]=gui_load_image(ref_parts[0].file);
  if(s->ref.tex[0]){
    for(int i=0;i<27;i++){
      icon_t *im=i?(s->ref.tex[i]=gui_load_image(ref_parts[i].file)):s->ref.tex[0];
      if (!im || im->width != ref_parts[i].width || im->height != ref_parts[i].height)
        return 0;
      for(UINTN k=0;k<im->width*im->height;k++){
        UINT32 c=im->pixels[k],a=c>>24;
        im->pixels[k]=(a<<24)|weighted(c,a);
      }
      s->bytes+=im->width*im->height*4;
    }
    s->snapshot=efi_allocate_pool(g->screen_width*g->screen_height*4);
    s->bytes+=g->screen_width*g->screen_height*4;
    return s->snapshot!=NULL;
  }
  for (int i = 0; i < NPARTS; i++) {
    icon_t *im = s->im[i] = gui_load_image(parts[i].path);
    if (!im || im->width != (UINTN)parts[i].box.w ||
        im->height != (UINTN)parts[i].box.h)
      return 0;
    s->bytes += im->width * im->height * 4;
    span_t *rows = s->rows[i] = efi_allocate_pool(im->height * sizeof(*rows));
    if (!rows)
      return 0;
    s->bytes += im->height * sizeof(*rows);
    for (UINTN y = 0; y < im->height; y++) {
      UINT32 *row = im->pixels + y * im->width;
      UINTN l = 0, r = im->width;
      while (l < r && !(row[l] >> 24))
        l++;
      while (r > l && !(row[r - 1] >> 24))
        r--;
      rows[y] = (span_t){l, r};
    }

  }
  s->sag = efi_allocate_pool(s->im[LINKS]->width * sizeof(*s->sag));
  s->bytes += s->im[LINKS]->width * sizeof(*s->sag);
  s->canvas = g->backbuffer;
  if (g->screen_width != W || g->screen_height != H) {
    s->canvas = efi_allocate_pool(W * H * 4);
    s->bytes += W * H * 4;
  }
  s->snapshot = efi_allocate_pool(g->screen_width * g->screen_height * 4);
  s->bytes += g->screen_width * g->screen_height * 4;
  if (!s->canvas || !s->snapshot || !s->sag) return 0;
  // 16x8 occupancy blocks with a halo for bilinear sampling and chain sag.
  icon_t *links=s->im[LINKS];
  s->columns=(links->width+15)/16;
  int bands=(links->height+7)/8;
  UINTN bytes=bands*s->columns*sizeof(UINT16);
  s->link_next=efi_allocate_pool(bytes);
  if(!s->link_next) return 0;
  s->bytes+=bytes;
  for(int band=0;band<bands;band++){
    int next=s->columns;
    for(int col=s->columns-1;col>=0;col--){
      int found=0;
      for(int y=band*8-5;y<band*8+14 && !found;y++){
        if(y<0 || y>=(int)links->height) continue;
        for(int x=col*16;x<col*16+17 && x<(int)links->width;x++)
          if(links->pixels[y*links->width+x]>>24){ found=1;break; }
      }
      if(found) next=col;
      s->link_next[band*s->columns+col]=next;
    }
  }
  register_edges(s);
  return 1;
}
static void release(scene_t *s) {
  for(int i=0;i<27;i++)if(s->ref.tex[i])gui_free_icon(s->ref.tex[i]);
  for (int i = 0; i < NPARTS; i++) {
    if (s->im[i])
      gui_free_icon(s->im[i]);

    if (s->rows[i])
      efi_free_pool(s->rows[i]);
  }
  if (s->canvas && s->canvas != s->g->backbuffer)
    efi_free_pool(s->canvas);
  if (s->snapshot)
    efi_free_pool(s->snapshot);
  if(s->link_next) efi_free_pool(s->link_next);
  if (s->sag)
    efi_free_pool(s->sag);
}

// A shallow parabolic sag between the innermost grip pixels. All links
// outside the two grip points follow their hand without any displacement.
static int sag_at(int x, int amount) {
  int t = x - 780;
  if (t <= 0 || t >= 315)
    return 0;
  return (INT64)4 * t * (315 - t) * amount * SUB / (315 * 315 * 1000);
}

static int lo(int a, int b) { return a < b ? a : b; }
static int hi(int a, int b) { return a > b ? a : b; }

// Bilinear premultiplied BGRA. The transparent boundary is part of the filter.
static UINT32 lerp4(UINT32 a, UINT32 b, int k) {
  UINT32 rb = ((a & 0xff00ff) * (256 - k) + (b & 0xff00ff) * k) >> 8;
  UINT32 ga = (((a >> 8) & 0xff00ff) * (256 - k) + ((b >> 8) & 0xff00ff) * k);
  return (rb & 0xff00ff) | (ga & 0xff00ff00);
}
static UINT32 over(UINT32 dst, UINT32 src) {
  unsigned a = src >> 24;
  if (a == 255)
    return src;
  if (!a)
    return dst;
  return (src & 0xffffff) + weighted(dst, 255 - a);
}
static UINT32 filtered(const icon_t *im, int u, int v) {
  int x = u >> 8, y = v >> 8, w = im->width, h = im->height;
  if (x < -1 || x >= w || y < -1 || y >= h)
    return 0;
  int fx = u & 255, fy = v & 255;
  const UINT32 *top = im->pixels + hi(y, 0) * w + hi(x, 0);
  const UINT32 *bottom = im->pixels + lo(y + 1, h - 1) * w + hi(x, 0);
  int next = x >= 0;
  UINT32 a = y < 0 || x < 0 ? 0 : *top, b = y < 0 || x + 1 >= w ? 0 : top[next];
  UINT32 c = y + 1 >= h || x < 0 ? 0 : *bottom,
         d = y + 1 >= h || x + 1 >= w ? 0 : bottom[next];
  return lerp4(lerp4(a, b, fx), lerp4(c, d, fx), fy);
}
#if defined(__SSE2__)
static __m128i mix8(__m128i a, __m128i b, __m128i k) {
  return _mm_add_epi16(
      a, _mm_srli_epi16(_mm_mullo_epi16(_mm_sub_epi16(b, a), k), 8));
}
// mix8 uses modular byte arithmetic; isolate each byte before packing.
static __m128i sample4(__m128i a, __m128i b, __m128i c, __m128i d, __m128i fx,
                       __m128i fy) {
  __m128i z = _mm_setzero_si128(), mask = _mm_set1_epi16(255);
  __m128i top = mix8(_mm_unpacklo_epi8(a, z), _mm_unpacklo_epi8(b, z), fx);
  __m128i bot = mix8(_mm_unpacklo_epi8(c, z), _mm_unpacklo_epi8(d, z), fx);
  __m128i left = _mm_and_si128(
      mix8(_mm_and_si128(top, mask), _mm_and_si128(bot, mask), fy), mask);
  top = mix8(_mm_unpackhi_epi8(a, z), _mm_unpackhi_epi8(b, z), fx);
  bot = mix8(_mm_unpackhi_epi8(c, z), _mm_unpackhi_epi8(d, z), fx);
  return _mm_packus_epi16(
      left,
      _mm_and_si128(
          mix8(_mm_and_si128(top, mask), _mm_and_si128(bot, mask), fy), mask));
}
#endif
static void translated_row(UINT32 *dst, const UINT32 *row, int stride,
                           int count, int fx, int fy) {
#if defined(__SSE2__)
  __m128i kx = _mm_set1_epi16(fx), ky = _mm_set1_epi16(fy);
  while (count >= 4) {
    __m128i c =
        sample4(_mm_loadu_si128((const __m128i *)row),
                _mm_loadu_si128((const __m128i *)(row + 1)),
                _mm_loadu_si128((const __m128i *)(row + stride)),
                _mm_loadu_si128((const __m128i *)(row + stride + 1)), kx, ky);
    __m128i alpha = _mm_srli_epi32(c, 24);
    if (_mm_movemask_epi8(_mm_cmpeq_epi32(alpha, _mm_set1_epi32(255))) == 65535)
      _mm_storeu_si128((__m128i *)dst, c);
    else if (_mm_movemask_epi8(_mm_cmpeq_epi32(alpha, _mm_setzero_si128())) !=
             65535) {
      UINT32 pixels[4];
      _mm_storeu_si128((__m128i *)pixels, c);
      for (int j = 0; j < 4; j++)
        dst[j] = over(dst[j], pixels[j]);
    }
    count -= 4;
    row += 4;
    dst += 4;
  }
#endif
  while (count--) {
    *dst = over(*dst, lerp4(lerp4(row[0], row[1], fx),
                            lerp4(row[stride], row[stride + 1], fx), fy));
    dst++;
    row++;
  }
}
static void layer(scene_t *s, int i) {
  icon_t *im = s->im[i];
  gui_rect_t b = parts[i].box, d = s->dirty;
  pose_t p = s->pose[i];
  int base_x = b.x * SUB + p.x, base_y = b.y * SUB + p.y;
  int tilt = (i == HEAD || i >= LIDS1) ? p.roll : 0;
  int pad = tilt || i == LINKS ? 7 : 1;
  int first = hi(d.y, (base_y >> 8) - pad);
  int last = lo(d.y + d.h, (base_y >> 8) + b.h + pad);
  int extend = b.y + b.h == H;
  if (extend)
    last = d.y + d.h;
  if (i == LINKS)
    for (int x = 0; x < b.w; x++)
      s->sag[x] = sag_at(b.x + x, p.roll);
  for (int y = first; y < last; y++) {
    int v = y * SUB - base_y;
    if (extend)
      v = lo(v, (b.h - 1) * SUB);
    int sy = v >> 8;
    int x0 = hi(d.x, (base_x >> 8) - pad),
        x1 = lo(d.x + d.w, (base_x >> 8) + b.w + pad);
    if (!tilt && i != LINKS && sy >= 0 && sy + 1 < b.h) {
      span_t a = s->rows[i][sy], c = s->rows[i][sy + 1];
      x0 = hi(x0, (base_x >> 8) + lo(a.first, c.first) - 1);
      x1 = lo(x1, (base_x >> 8) + hi(a.end, c.end) + 2);
      int l = hi(x0, (base_x + 255) >> 8),
          r = lo(x1, ((base_x + 255) >> 8) + b.w - 1);
      if (l < r) {
        for (int x = x0; x < l; x++)
          s->canvas[y * W + x] =
              over(s->canvas[y * W + x], filtered(im, x * SUB - base_x, v));
        int u = l * SUB - base_x;
        translated_row(s->canvas + y * W + l, im->pixels + sy * b.w + (u >> 8),
                       b.w, r - l, u & 255, v & 255);
        x0 = r;
      }
    }
    // Inverse rigid motion about the neck; take one sample per destination
    // pixel, so tilted rows cannot leave holes. Angles are below 0.2 degrees.
    int u0 = x0 * SUB - base_x;
    int u = u0 - (INT64)((b.y - 690) * SUB + v) * tilt / 1000000;
    INT64 vv = (INT64)v * 1000000 + (INT64)((b.x - 960) * SUB + u0) * tilt;
    for (int x = x0; x < x1;) {
      if(i==LINKS && sy>=0 && sy<b.h && u>=0 && (u>>8)<b.w){
        int col=u/(16*SUB);
        int next=s->link_next[(sy/8)*s->columns+col];
        if(next>col){
          int jump=lo(x1-x,next*16-(u>>8));
          x+=jump; u+=jump*SUB; continue;
        }
      }
      int sv = tilt ? (int)(vv / 1000000) : v;
      int iy = sv >> 8, ix = u >> 8;
      // A four-pixel group at maximum tilt varies by <0.007 px vertically.
      // Filter it together only when all samples stay on the same two rows.
      if (tilt && x + 4 <= x1 && ix >= 0 && ix + 4 < b.w && iy >= 0 &&
          iy + 1 < b.h &&
          ((int)((vv + 3 * (INT64)SUB * tilt) / 1000000) >> 8) == iy) {
        int middle = (int)((vv + (INT64)SUB * tilt) / 1000000);
        translated_row(s->canvas + y * W + x, im->pixels + iy * b.w + ix, b.w,
                       4, u & 255, middle & 255);
        x += 4;
        u += 4 * SUB;
        vv += 4 * (INT64)SUB * tilt;
        continue;
      }
      if (i == LINKS)
        sv -= s->sag[hi(0, lo(b.w - 1, u >> 8))];
      UINT32 c = filtered(im, u, sv);
      if (i == LINKS && p.light && (c & 255) > 145 && c >> 24 == 255)
        c = 0xff000000 | blend(c, 0xffffff, p.light);
      UINT32 *dst = s->canvas + y * W + x;
      *dst = over(*dst, c);
      x++;
      u += SUB;
      vv += (INT64)SUB * tilt;
    }
  }
}
// Inverse small-angle rotation and scale about the ring. Picking and rendering
// use identical increments, including the current motion and selection tween.
typedef struct {
  int u, v, du, dv;
} sample_t;
static sample_t sample(scene_t *s, int n, int x, int y) {
  int i = pendants[n], ax = anchor_x[n], ay = anchor_y[n];
  pose_t p = s->pose[i];
  int dx = (x - ax) * SUB - p.x, dy = (y - ay) * SUB - p.y;
  int du = FP * 1000 / p.scale, dv = -(INT64)du * p.roll / 1000000;
  return (sample_t){
      (ax - parts[i].box.x) * FP + ((INT64)dx * du - (INT64)dy * dv) / SUB,
      (ay - parts[i].box.y) * FP + ((INT64)dx * dv + (INT64)dy * du) / SUB, du,
      dv};
}
static int inside(icon_t *im, int u, int v) {
  return u >= 0 && v >= 0 && (UINTN)(u >> 16) < im->width &&
         (UINTN)(v >> 16) < im->height;
}
static void pendant(scene_t *s, int n) {
  int i = pendants[n];
  icon_t *im = s->im[i];
  pose_t p = s->pose[i];
  int cx = anchor_x[n] + (p.x >> 8), cy = anchor_y[n] + (p.y >> 8);
  for (int y = cy - 12; y < cy + 210 && y < H; y++) {
    if (y < s->dirty.y || y >= s->dirty.y + s->dirty.h)
      continue;
    int left = cx - 118, right = cx + 122;
    if (left < s->dirty.x)
      left = s->dirty.x;
    if (right > s->dirty.x + s->dirty.w)
      right = s->dirty.x + s->dirty.w;
    sample_t q = sample(s, n, left, y);
    for (int x = left; x < right; x++, q.u += q.du, q.v += q.dv) {
      UINT32 c = filtered(im, q.u >> 8, q.v >> 8);
      UINT32 a = c >> 24;
      if (!a)
        continue;
      UINT32 rgb = p.light < 256
                       ? blend(0, c, p.light)
                       : blend(c, (a << 16) | (a << 8) | a, p.light - 256);
      UINT32 *dst = s->canvas + y * W + x;
      *dst = over(*dst, (a << 24) | rgb);
    }
  }
}
static void raster(scene_t *s, int lid) {
  gui_rect_t d = s->dirty;
  for (int y = d.y; y < d.y + d.h; y++)
    CopyMem(s->canvas + y * W + d.x, s->im[WALL]->pixels + y * W + d.x,
            d.w * 4);
  for (int i = TORSO; i < LIDS1; i++) {
    if (i == GREEN || i == RED)
      continue;
    layer(s, i);
    if (i == HEAD && lid) {
      int stage = (lid * 12 + 127) / 256;
      if (stage)
        layer(s, LIDS1 + stage - 1);
    }
  }
  for (int n = 0; n < 2; n++)
    pendant(s, n);
  if (s->canvas != s->g->backbuffer) {
    gui_rect_t v = s->view;
    for (int y = 0; y < v.h; y++) {
      UINT32 *out = s->g->backbuffer + (v.y + y) * s->g->screen_width + v.x;
      int vy = (INT64)y * (H - 1) * SUB / (v.h > 1 ? v.h - 1 : 1);
      const UINT32 *row = s->canvas + (vy >> 8) * W;
      const UINT32 *below = vy >> 8 < H - 1 ? row + W : row;
      int ux = 0, inc = (W - 1) * FP / (v.w > 1 ? v.w - 1 : 1);
      for (int x = 0; x < v.w; x++, ux += inc) {
        int k = ux >> 16, next = lo(k + 1, W - 1), fx = (ux >> 8) & 255;
        out[x] = blend(blend(row[k], row[next], fx),
                       blend(below[k], below[next], fx), vy & 255);
      }
    }
  }
}
static int blink(UINT64 age) {
  if (age >= 168000)
    return 0;
  return age < 65000 ? smooth(age / 65) * 256 / 1000
                     : 256 - smooth((age - 65000) / 103) * 256 / 1000;
}
static void poses(scene_t *s, UINT64 t, int mix, int emphasis) {
  // Quintic ease has zero velocity and acceleration at each end. Keep the
  // idle clock running under the entrance and gently bring its amplitude up.
  double u = t >= 2040000 ? 1.0 : (double)t / 2040000.0;
  double eased = u * u * u * (10.0 + u * (-15.0 + 6.0 * u));
  double tail = 1.0 - eased;
  int gain = smooth((INT64)t / 1600);
  UINT64 idle = t;
  // Phase modulation changes the instantaneous breathing period without
  // ever resetting a cycle. Terms are deliberately much smaller than a pixel.
  UINT64 clock = idle + 180000 + 180 * wave(idle, 29700000);
  int amplitude = 870 + wave(idle, 23600000) / 9;
  int breath = wave(clock, 6100000) * amplitude / 1000 * gain / 1000;
  int shoulder = wave(clock + 6100000 - 170000, 6100000) * gain / 1000;
  int slow = wave(idle, 9400000) * gain / 1000;
  int glance = wave(idle, 17700000);
  glance = smooth((glance - 790) * 5) * wave(idle, 2900000) / 1000;
  int wrist = smooth((wave(idle, 21300000) - 830) * 6) * wave(idle, 3200000) / 1000;
  int settle = t > 1520000 && t < 2550000
                   ? wave(t - 1520000, 1030000) *
                       smooth((t - 1520000) / 200) / 1000 *
                       (1000 - smooth((t - 1520000) / 1030)) / 1000 : 0;
  int body = (int)(H * SUB * tail) + SUB * (3 * breath + settle) / 1000;
  int hands = body + (int)(SUB * 170 * u * u * (1-u) * (1-u)) +
              SUB * (shoulder + slow / 3 + wrist * gain / 1200) / 1900;
  int sway = SUB * slow / 1450;
  s->pose[TORSO] = (pose_t){sway,body,0,1000,256};
  s->pose[HEAD] = (pose_t){sway + SUB * (slow + glance * gain / 1000) / 2300,
                           body + SUB * shoulder / 2100,
                           slow + glance * gain / 1100,1000,256};
  for (int i = LIDS1; i < NPARTS; i++)
    s->pose[i] = s->pose[HEAD];
  for (int i = ARM_RIGHT; i <= MOUNT_RED; i++)
    s->pose[i] = (pose_t){sway, hands, 0, 1000, 0};
  int settling = (int)(wave(t, 1250000) * tail) + settle / 2;
  int sag = settling * 2 + wave(idle, 5700000) * gain / 1000;
  s->pose[LINKS].roll = sag;
  s->pose[MOUNT_RED].y += sag_at(anchor_x[0], sag);
  s->pose[MOUNT_GREEN].y += sag_at(anchor_x[1], sag);
  s->pose[LINKS].light = (wave(idle, 5131000) + 1000) / 360;
  for (int n = 0; n < 2; n++) {
    int active = n ? mix : 1000 - mix;
    // The horizontal drive is the same as the wrists'. The slightly different
    // phase lags keep the rings attached while the pendant tips trail them.
    UINTN lag = n ? 240000 : 310000;
    int trailing = wave(idle + 9400000 - lag, 9400000);
    int angle = settling * 14 + trailing * gain / 185;
    s->pose[pendants[n]] =
        (pose_t){sway, s->pose[n ? MOUNT_GREEN : MOUNT_RED].y, angle,
                 1000 + (-50 + 200 * active / 1000) * emphasis / 1000,
                 256 + (-28 + 36 * active / 1000) * emphasis / 1000};
  }
}
#include "reference_draw.h"
static int hit(scene_t *s, int gallery, int x, int y) {
  if(gallery && s->ref.tex[0]) return ref_hit(s,x,y);
  x = (x - s->view.x) * W / s->view.w;
  y = (y - s->view.y) * H / s->view.h;
  for (int n = 0; n < 2; n++) {
    if (!gallery) {
      if (x >= 200 && x < 640 && y >= 455 + n * 100 && y < 539 + n * 100)
        return n;
    } else if (s->pose[pendants[n]].scale) {
      sample_t q = sample(s, n, x, y);
      icon_t *im = s->im[pendants[n]];
      if (inside(im, q.u, q.v) &&
          im->pixels[(q.v >> 16) * im->width + (q.u >> 16)] >> 24 > 127)
        return n;
    }
  }
  return -1;
}
// A black framebuffer is submitted between scenes, even when one update
// takes longer than the fade. The menu snapshot is never mixed with ALBUMS.
static void expose(UINT32 *out, const UINT32 *src, UINTN count, int exposure) {
  for (UINTN j=0;j<count;j++) out[j]=blend(0,src[j],exposure);
}
static void fade_snapshot(scene_t *s, int reveal, UINTN duration) {
  gui_state_t *g=s->g;
  UINTN count=g->screen_width*g->screen_height;
  cursor_lift(g);
  CopyMem(s->snapshot,g->backbuffer,count*4);
  UINT64 start=arch_now_us();
  int k;
  do {
    k=smooth((arch_now_us()-start)/duration)*256/1000;
    expose(g->backbuffer,s->snapshot,count,reveal?k:256-k);
    gui_present(g);
    if(g->sound_poll) g->sound_poll();
  } while(k<256);
}

// Keep FAT writes out of the measured frame loop. Totals include slow frames;
// only the percentile histogram saturates, at 512 ms. Max retains the true gap.
typedef struct {
  UINT32 bins[2049];
  UINT64 last, first, worst, raster_us, present_us;
  UINTN frames;
} frame_stats_t;
static void note_frame(frame_stats_t *st, UINT64 start, UINT64 drawn,
                       UINT64 end) {
  if (st->frames) {
    UINT64 gap = end - st->last;
    st->bins[gap / 250 < 2048 ? gap / 250 : 2048]++;
    if (gap > st->worst)
      st->worst = gap;
  } else
    st->first = end;
  st->last = end;
  st->raster_us += drawn - start;
  st->present_us += end - drawn;
  st->frames++;
}
static UINTN percentile(frame_stats_t *st, UINTN pct) {
  UINTN count = 0, target = ((st->frames - 1) * pct + 99) / 100;
  for (UINTN bin = 0; bin < 2049; bin++) {
    count += st->bins[bin];
    if (count >= target)
      return bin == 2048 ? st->worst : (bin + 1) * 250;
  }
  return 512250;
}
static void report(frame_stats_t *st, UINTN bytes) {
  if (st->frames < 2)
    return;
  CHAR16 msg[220];
  SPrint(msg, sizeof(msg),
         L"yeat motion frames=%d elapsed_ms=%d mean_gap_us=%d p95_upper_us=%d "
         L"p99_upper_us=%d max_us=%d raster_us=%d present_us=%d bytes=%d",
         (int)st->frames, (int)((st->last - st->first) / 1000),
         (int)((st->last - st->first) / (st->frames - 1)),
         (int)percentile(st, 95), (int)percentile(st, 99), (int)st->worst,
         (int)(st->raster_us / st->frames), (int)(st->present_us / st->frames),
         (int)bytes);
  efi_log(msg);
}

// Hermite interpolation carries both position and velocity across a reversal.
typedef struct {
  double start, velocity, target;
  UINT64 since;
} tween_t;
static double selection(const tween_t *tr, UINT64 now, double *velocity) {
  double t = (double)(now - tr->since) / 400000;
  if (t >= 1) {
    *velocity = 0;
    return tr->target;
  }
  double delta = tr->target - tr->start, r = 1 - t;
  *velocity = 6 * t * r * delta + r * (1 - 3 * t) * tr->velocity;
  return tr->start + t * t * (3 - 2 * t) * delta + t * r * r * tr->velocity;
}

/* Older theme files assigned the pendants by these two labels, in either
 * order. Preserve that mapping when both are present. New themes use order. */
static UINTN pendant_index(boot_entry_t *entries, int choice) {
  UINTN previous[2] = {~(UINTN)0, ~(UINTN)0};
  UINTN index = 0;
  for (boot_entry_t *e = entries; e; e = e->next, index++) {
    if (!e->name) continue;
    if (!efi_strcmp(e->name, L"Windows 11")) previous[0] = index;
    if (!efi_strcmp(e->name, L"CachyOS")) previous[1] = index;
  }
  if (previous[0] != ~(UINTN)0 && previous[1] != ~(UINTN)0)
    return previous[choice];
  return (UINTN)choice;
}

int yeat_run(gui_state_t *g, boot_entry_t **entry) {
  if (!g->background || g->screen_width < 16 || g->screen_height < 9 ||
      g->screen_width > 8192 || g->screen_height > 8192)
    return 0;
  scene_t s = {.g = g};
  if (!load(&s)) {
    release(&s);
    return 0;
  }
  int gallery = 0, choice = 0, refresh = 1, old_lid = -1, old_blend = -1;
  UINT64 entered = 0, next_blink = 0;
  tween_t tween = {0};
  frame_stats_t stats = {0};
  UINT32 seed = (UINT32)arch_now_us();

  for (;;) {
    gui_pointer_event_t p;
    gui_pointer_read(g, &p);
    int hover = (p.moved || p.clicked) ? hit(&s, gallery, p.x, p.y) : -1;
    int select = hover >= 0 ? hover : choice,
        activate = p.clicked && hover >= 0, esc = 0;
    EFI_INPUT_KEY key;
    if (!EFI_ERROR(ST->ConIn->ReadKeyStroke(ST->ConIn, &key))) {
      esc = key.ScanCode == SCAN_ESC || key.UnicodeChar == 27;
      if (key.ScanCode == SCAN_LEFT || (!gallery && key.ScanCode == SCAN_UP))
        select = 0;
      if (key.ScanCode == SCAN_RIGHT || (!gallery && key.ScanCode == SCAN_DOWN))
        select = 1;
      if (key.UnicodeChar == 13)
        activate = 1;
    }
    UINT64 now = arch_now_us();
    if (esc && gallery) {
      fade_snapshot(&s, 0, 260);
      menu(&s, 0);
      fade_snapshot(&s, 1, 320);
      report(&stats, s.bytes);
      gallery = 0;
      choice = select = 0;
      refresh = 1;
      activate = 0;
    }
    if (choice != select) {
      if (gallery) {
        double velocity;
        double position = selection(&tween, now, &velocity);
        tween = (tween_t){position, velocity, select * 1000., now};
      }
      choice = select;
      refresh = 1;
    }
    if (activate && gallery) {
      fade_snapshot(&s, 0, 190);
      report(&stats, s.bytes);
      UINTN target = pendant_index(g->entries, choice);
      *entry = NULL;
      UINTN index = 0;
      for (boot_entry_t *e = g->entries; e; e = e->next, index++)
        if (index == target) {
          *entry = e;
          g->selected = index;
          break;
        }
      g->action = *entry ? VISOR_ACTION_BOOT : VISOR_ACTION_RESCUE;
      break;
    }
    if (activate && !gallery) {
      if (choice) {
        g->action = VISOR_ACTION_RESCUE;
        break;
      }
      fade_snapshot(&s, 0, 280);
      gallery = 1;
      s.ref.last=0;
      old_blend = -1;
      entered = arch_now_us();
      next_blink = entered + 4700000;
      SetMem(&stats, sizeof(stats), 0);
      tween = (tween_t){0, 0, 0, entered};
      refresh = 1;
      now = entered;
    }
    if (gallery) {
      UINT64 age = now - entered;
      UINTN closing = 137 + seed % 19;
      UINTN hold = 23 + (seed >> 8) % 14;
      UINTN opening = 240 + (seed >> 16) % 39;
      UINT64 first_blink=s.ref.tex[0]?1300000:1810000;
      UINT64 blink_duration=s.ref.tex[0]?(closing+hold+opening)*1000:168000;
      UINT64 blink_age=age>=first_blink?age-first_blink:blink_duration;
      if(now>=next_blink) {
        blink_age=now-next_blink;
        if(blink_age>=blink_duration){
          seed=seed*1664525u+1013904223u;
          next_blink=now+3000000+seed%3900000;
        }
      }
      int lid;
      if(s.ref.tex[0]){
        if(blink_age<closing*1000) lid=smooth(blink_age/closing)*256/1000;
        else if(blink_age<(closing+hold)*1000) lid=256;
        else if(blink_age>=blink_duration) lid=0;
        else {
          double t=(double)(blink_age-(closing+hold)*1000)/(opening*1000);
          double r=1-t;
          lid=(int)(256*r*r*r*(1+3*t));
        }
      }else lid=blink(blink_age);
      double velocity;
      int mix = hi(0, lo(1000, (int)selection(&tween, now, &velocity)));
      pose_t old[NPARTS];
      CopyMem(old, s.pose, sizeof(old));
      poses(&s, age, mix, smooth(((INT64)age - 1640000) / 400));
      int menu_blend = smooth(age / 870) * 256 / 1000;
      if (CompareMem(old, s.pose, sizeof(old)) || lid != old_lid ||
          menu_blend != old_blend)
        refresh = 1;
      old_lid = lid;
      old_blend = menu_blend;
      if (s.ref.tex[0]) refresh=1;
      if (refresh) {
        cursor_lift(g);
        s.dirty = (gui_rect_t){0, 0, W, H};
        if (age > 2450000 && !CompareMem(old + TORSO, s.pose + TORSO,
                                         (LINKS - TORSO) * sizeof(pose_t))) {
          s.dirty = (gui_rect_t){720, 400, 475, 590};
        }
        if(s.ref.tex[0]){
          s.dirty=(gui_rect_t){0,0,W,H};
          reference_draw(&s,age,mix,lid);
        }else raster(&s,lid);
        if (menu_blend < 256) {
          expose(g->backbuffer,g->backbuffer,g->screen_width*g->screen_height,menu_blend);
        }
        if (g->cursor_active)
          cursor_compose(g);
        UINT64 drawn = arch_now_us();
        if (s.canvas == g->backbuffer && s.dirty.w < W && !p.moved &&
            g->fb_fast &&
            g->pixel_format == PixelBlueGreenRedReserved8BitPerColor) {
          UINT32 *fb = (UINT32 *)g->gop->Mode->FrameBufferBase;
          for (int y = s.dirty.y; y < s.dirty.y + s.dirty.h; y++)
            CopyMem(fb + y * g->pixels_per_scanline + s.dirty.x,
                    s.canvas + y * W + s.dirty.x, s.dirty.w * 4);
        } else
          gui_present(g);
        note_frame(&stats, now, drawn, arch_now_us());
      }
    } else if (refresh) {
      cursor_lift(g);
      menu(&s, choice);
      if (g->cursor_active)
        cursor_compose(g);
      gui_present(g);
    }
    if (!refresh && p.moved && g->cursor_active)
      cursor_move(g);
    if (g->sound_poll)
      g->sound_poll();
    if (!refresh)
      BS->Stall(500);
    refresh = 0;
  }
  cursor_lift(g);
  release(&s);
  g->running = 0;
  return 1;
}
