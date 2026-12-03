// The grass of deki-grass: every blade a solid shape, no picture cut out.
//
// The mesh holds the blades of three rings of tufts round the camera, once.
// GrassVertex stands each tuft on the ground where it is in the world: the
// camera's cell plus the tuft's place in its ring, a little off the cell's
// middle by a hash of the world cell, so a tuft stays where it is as the
// camera moves. A further ring draws some of the nearer ring's tufts, the
// same ones, so the grass thins out with distance and never changes. It
// grows where the ground's picture says, takes the ground's colour, bends
// with the wind and is lit and shadowed at its corners;
// GrassPixel only lays the haze over. Blades as Ghost of Tsushima's
// (Wohllaib, GDC 2021) as far as a few corners allow: pointed, the ground's
// colour at the root, leaning out of the tuft, each its own shade, now and
// then a dry one. Its colours are half (16-bit where the GPU has it); where a
// blade stands is float.
//
// What GrassComponent gives it:
//
//   position     the tuft's cell, relative to the camera's (x, z), and its ring (y)
//   normal       the ground: its side, its lowest height and its range of heights
//   uv           which blade of the tuft (x) and which corner of the blade (y):
//                0, 1 the base, 2, 3 the middle (close to the camera only),
//                4 the tip
//   color        red, green, blue: the blades a tuft in each ring, as bytes
//   uTexture1    the ground: height in red and green (high and low byte), where
//                grass grows in blue
//   uTexture2    twice as wide: the ground's own colour on the left, the
//                blades' colour on the right (the same, but grass-coloured
//                where little grass grows)
//   uTexture3    smooth noise tiling every kNoiseRepeat metres: the tall and
//                short patches in red, the gusts in green and blue
//   uParams      the nearest tufts' spacing, the radius, the blades' height
//   uColor       red and green: the wind's way (x and z, 0 to 1 for -1 to 1);
//                blue: how hard; alpha: a blade's width, 1 for 0.3 m
//
// And the scene's wind from deki-3d (uWind): how far its air has moved,
// which rolls the gusts across the field.
//
// The object should sit at the Terrain's origin, unturned and unscaled.

static const float kRingCells[3] = { 1.0, 2.0, 6.0 };      // GrassComponent.cpp's kRingCells
static const float kAllStand = 0.08;                        // and kAllStand
// How much wider and taller than near ones the blades of the sparsest tufts
// are (the furthest ring's), so fewer tufts further out cover the ground;
// and how fast they widen as the tufts thin out (as the power of how far
// apart the tufts are), a little faster than they thin, as fewer blades
// leave gaps. Kept small: far blades grown much bigger than near ones are
// seen to swell as the camera moves away. Edge-on blades turned to the eye
// and the ground's own colour under them fill the rest.
static const float kWidest = 1.6;
static const float kTallest = 1.1;
static const float kWidening = 1.4;
// How far a tuft or blade takes to go as the grass thins out: while what
// stands falls by this share. Walking on, one takes as long to come.
static const float kShrinking = 2.0;
// How tall a tuft or blade that is just coming is, as a share of its height:
// it comes mostly by widening and taking its colour and its light out of the
// ground's, so the eye does not catch blades rising out of the ground.
static const float kComingTall = 0.85;
// How far up a curved blade its middle corners are; and how much darker than
// the tip they are.
static const float kMiddle = 0.55;
static const float kMiddleShade = 0.82;
// Where the curved blades have straightened, as a share of kAllStand of the
// radius (GrassComponent.cpp's kCurvedTo): past it they have three corners.
static const float kCurvedTo = 0.75;
static const float kTwoPi = 6.2831853;
// How far a blade seen edge on turns to face the eye: pushed aside by this
// much of its width along the line of sight (2: one seen edge on turns 63
// degrees).
static const float kTurnToEye = 2.0;
static const float kGoldenAngle = 2.3999632;
// Metres before uTexture3's noise repeats (GrassComponent.cpp's
// kNoiseRepeat). Its gusts move with the air; the smaller ones are read this
// many times finer and also roll across it, this many metres a second the
// way kShortWay says.
static const float kNoiseRepeat = 192.0;
static const float kShortScale = 1.7;
static const float kShortSpeed = 4.0;
static const float2 kShortWay = float2(-0.66, 0.75);

// 64 random bits from a whole-number place (Jarzynski and Olano, "Hash
// Functions for GPU Rendering", 2020: pcg2d). One gives a tuft or a blade all
// its random numbers, a few integer sums in place of a float hash each: on a
// small GPU the corners are the grass's cost.
uint2 Pcg2(uint2 v)
{
    v = v * 1664525u + 1013904223u;
    v.x += v.y * 1664525u;
    v.y += v.x * 1664525u;
    v = v ^ (v >> 16u);
    v.x += v.y * 1664525u;
    v.y += v.x * 1664525u;
    v = v ^ (v >> 16u);
    return v;
}

// Byte `at` (0 to 3) of `bits`, as 0 to 1; and its two halves.
float ByteOf(uint bits, uint at)
{
    return (float((bits >> (at * 8u)) & 255u) + 0.5) * (1.0 / 256.0);
}

float2 HalvesOf(uint bits)
{
    return (float2(float(bits & 65535u), float(bits >> 16u)) + 0.5) * (1.0 / 65536.0);
}

// Which of a cell's finer cells, `across` x `across` of them, keeps its tuft
// in the ring further out: one by a hash of the cell, the same every frame.
float2 Keeper(float2 cell, float level, float across)
{
    const uint2 bits = Pcg2(uint2(int2(cell)) + uint2(uint(level * 7919.0), uint(level * 104729.0)));
    return floor(HalvesOf(bits.x) * (across - 0.001));
}

// Whether `cell` is the keeper of the cell it lies in, `across` times
// coarser.
bool Keeps(float2 cell, float level, float across)
{
    const float2 parent = floor(cell / across);
    const float2 keeper = Keeper(parent, level, across);
    const float2 own = cell - parent * across;
    return keeper.x == own.x && keeper.y == own.y;
}

// How much is left of a tuft or blade that stands while more than `place` of
// the tufts do (0: always): all of it while many more stand, none once
// fewer do, shrinking into the ground between.
float Left(float standing, float place)
{
    return place > 0.0 ? saturate((standing / place - 1.0) / kShrinking) : 1.0;
}

Blade GrassVertex(VertexIn v)
{
    Blade o;
    o.colour = half3(0.0h, 0.0h, 0.0h);
    o.haze = half4(0.0h, 0.0h, 0.0h, 0.0h);

    const int ring = (int)(v.position.y + 0.5);
    const float fine = uParams.x;   // the nearest ring's cell
    const float radius = uParams.y;
    const float3 origin = float3(uModel[0][3], uModel[1][3], uModel[2][3]);
    const float2 eye = uEye.xz - origin.xz;

    // The tuft, on the nearest ring's grid of cells in the world. A cell of
    // a further ring holds whole cells of the ring before it and draws the
    // tuft of one of them (Keeper), so a far tuft is one that stood there
    // close up, with the same blades: walking on, the grass thins out or
    // fills in, and never moves. `kept`: how many rings' edges the tuft
    // carries on past (2: out to the radius).
    const float across1 = kRingCells[1] / kRingCells[0];
    const float across2 = kRingCells[2] / kRingCells[1];
    float2 cell = floor(eye / (fine * kRingCells[ring])) + v.position.xz;
    float kept = 0.0;
    if (ring == 2)
    {
        cell = cell * across2 + Keeper(cell, 2.0, across2);
        kept = 2.0;
    }
    else if (ring == 1)
    {
        kept = Keeps(cell, 2.0, across2) ? 2.0 : 1.0;
    }
    if (ring >= 1)
    {
        cell = cell * across1 + Keeper(cell, 1.0, across1);
    }
    else if (Keeps(cell, 1.0, across1))
    {
        kept = Keeps(floor(cell / across1), 2.0, across2) ? 2.0 : 1.0;
    }
    // The tuft's random numbers: where in its cell it stands, how tall its
    // blades are and the way they face (x, a byte each); its place in the
    // queue as grass thins out, and when its turn comes (y).
    const uint2 tuftBits = Pcg2(uint2(int2(cell)));
    const float2 base = (cell + float2(ByteOf(tuftBits.x, 0u), ByteOf(tuftBits.x, 1u))) * fine;
    const float queue = HalvesOf(tuftBits.y).x;
    const float d = length(base - eye);

    // Out of sight, and nothing more worked out for it: most of the rings'
    // corners are not shown (another ring's, past the radius, thinned out,
    // where no grass grows), and the rest of this is the cost. So each test
    // comes as soon as what it needs is known.
    o.clip = float4(2.0, 2.0, 2.0, 1.0);

    // Drawn by this ring from where the ring before hands it on to where
    // this one hands it on: there the tuft is the same in both rings, so
    // nothing changes as it passes from one to the other.
    const float allStand = kAllStand * radius;
    const float from = ring == 0 ? -1.0 : allStand * kRingCells[ring];
    const float upTo = ring == 2 ? radius : allStand * kRingCells[ring + 1];
    if (d < from || d >= upTo || uInMirror != 0)
    {
        return o;
    }

    // Thinning out, smoothly with distance: every tuft stands out to
    // allStand, then fewer by the square of the distance, so about as many
    // stand on the screen at every distance, down to the furthest ring's.
    // Each tuft has its place in that queue: the furthest ring's first,
    // then the middle ring's, then the rest, so a ring has all the tufts
    // that still stand where it draws. Each shrinks into the ground as its
    // turn comes, alone.
    const float lastAll = 1.0 / (kRingCells[1] * kRingCells[1]);
    const float lastFew = 1.0 / (kRingCells[2] * kRingCells[2]);
    const float standing = max(allStand * allStand / max(d * d, 1e-4), lastFew);
    const float turnOf = HalvesOf(tuftBits.y).y;
    const float place = kept >= 2.0 ? 0.0 : (kept >= 1.0 ? lerp(lastFew, lastAll, turnOf) : lerp(lastAll, 1.0, turnOf));
    float handed = Left(standing, place);
    if (handed <= 0.0)
    {
        return o;
    }

    // This blade of the tuft. A tuft has fewer blades further out (the
    // blades a tuft in each ring: red, green, blue); a blade it loses there
    // takes its place in the queue as the tufts that go there do.
    const float blade = v.uv.x;
    const uint2 bladeBits = Pcg2(tuftBits + uint2(uint(blade) * 2654435769u, 0u));  // the blade's random numbers
    const float blades1 = floor(v.color.g * 255.0 + 0.5);
    const float blades2 = floor(v.color.b * 255.0 + 0.5);
    if (blade >= blades2)
    {
        const float turn = ByteOf(bladeBits.x, 3u);
        handed = min(handed, Left(standing, blade >= blades1 ? lerp(lastAll, 1.0, turn) : lerp(lastFew, lastAll, turn)));
        if (handed <= 0.0)
        {
            return o;
        }
    }

    // How far apart the tufts that stand here are, in the nearest ring's
    // cells: the blades are wider (up to kWidest) and taller, so the ones
    // left cover the ground, and the same at a distance in every ring.
    const float apart = clamp(d / allStand, 1.0, kRingCells[2]);
    const float ringWide = min(pow(apart, kWidening), kWidest);
    const float ringTall = lerp(1.0, kTallest, (apart - 1.0) / (kRingCells[2] - 1.0));

    // Spread over the share of the ground the tuft has where it is the last
    // one left (its ring cell, as far out as it is kept), so the blades of
    // neighbouring tufts mingle into one carpet at every distance. The same
    // close up as far away: a spread that followed the distance slid every
    // blade sideways as the camera walked. Each turns a golden angle from
    // the one before, so a tuft's first blades spread round it however many
    // it has.
    const float spread = kept >= 2.0 ? kRingCells[2] : (kept >= 1.0 ? kRingCells[1] : kRingCells[0]);
    const float r1 = ByteOf(bladeBits.x, 0u);
    const float angle = (blade + r1 * 0.6) * kGoldenAngle + queue * kTwoPi;
    const float3 outward = float3(cos(angle), 0.0, sin(angle));
    const float2 stands = base + outward.xz * (fine * spread * 0.55 * sqrt(r1));

    // The ground where the blade stands, not the tuft's middle: a far tuft
    // spreads its blades up to a metre, and from the middle a blade at a
    // meadow's edge stood out on the sand.
    const float side = v.normal.x;
    const float2 at = stands / side + 0.5;
    if (at.x <= 0.0 || at.x >= 1.0 || at.y <= 0.0 || at.y >= 1.0)
    {
        return o;
    }
    const float4 field = uTexture1.SampleLevel(uTexture1Sampler, at, 0.0);
    const float grows = field.b;
    if (queue >= grows)
    {
        return o;
    }
    const float groundHeight = v.normal.y + (field.r * 65280.0 + field.g * 255.0) / 65535.0 * v.normal.z;
    const float3 foot = float3(stands.x, groundHeight, stands.y);
    const float r2 = ByteOf(bladeBits.x, 1u);
    const float r3 = ByteOf(bladeBits.x, 2u);
    const float r4 = HalvesOf(bladeBits.y).x;

    // This corner of the blade: the root's two, the middle's two (a blade
    // close to the camera has them) or the tip.
    const float role = v.uv.y;
    const float up = role > 3.5 ? 1.0 : (role > 1.5 ? kMiddle : 0.0);
    const float sideOf = role > 3.5 ? 0.0 : (role == 0.0 || role == 2.0 ? -1.0 : 1.0);
    const float halfWidth = 0.5;
    const float upper = up > 0.25 ? 1.0 : 0.0;
    // How curved a close blade is (Ghost of Tsushima's): all of it close
    // up, none from kCurvedTo on, where the blades have three corners. As
    // it straightens its middle corners slide onto the line from root to
    // tip, so it turns into the one triangle with nothing seen to
    // change. 1 the curve, 0 the line, as a share of how far up a corner is.
    const float curve = 1.0 - smoothstep(allStand * kCurvedTo * 0.5, allStand * kCurvedTo, d);
    const float along = lerp(1.0, up, curve);
    // A root takes the ground's own colour, so the blades rise out of it;
    // the rest the blades'. One read, from the half its corner needs.
    const float edgeTexel = 0.5 / 512.0;  // GrassComponent.cpp's kField
    const float2 colourAt = float2(clamp(at.x, edgeTexel, 1.0 - edgeTexel) * 0.5 + upper * 0.5, at.y);
    const half3 ground = half3(uTexture2.SampleLevel(uTexture2Sampler, colourAt, 0.0).rgb);
    // Towards the radius blades go as a thinned out one does, so none pops.
    const float fade = 1.0 - smoothstep(radius * 0.7, radius, d);
    // Eased at both ends: the eye catches a change that starts or stops
    // sharply.
    const float coming = smoothstep(0.0, 1.0, handed) * fade;
    // And from half way out they take the ground's colour, so where the
    // grass ends the carpet and the bare ground beyond it match; as does
    // one that is going.
    const float intoGround = max(smoothstep(radius * 0.45, radius * 0.95, d), 1.0 - coming);

    // Patches: the grass is taller in some places than others, in soft
    // patches a few metres across, as a meadow is.
    const float patch = uTexture3.SampleLevel(uTexture3Sampler, base * (1.0 / kNoiseRepeat), 0.0).r;

    // A tuft is a clump, as Ghost of Tsushima's grass is (Wohllaib, GDC
    // 2021): its blades face about the same way, each a little off it, and
    // are about as tall as each other and as shaded, so a field reads as
    // clumps of grass and not as blades strewn at random.
    const float turn = (ByteOf(tuftBits.x, 3u) + (r4 - 0.5) * 0.2) * kTwoPi;
    float3 across = float3(cos(turn), 0.0, sin(turn));
    // A blade seen edge on is a line, and the ground shows through where
    // it stands: it turns most of the way to face the eye, so as many
    // blades cover more of the ground. Only a blade's width turns: it still
    // leans out of its tuft. Not close up, where the way to the eye swings
    // as the camera walks past and the blades were seen to turn with it;
    // further out it hardly changes.
    const float2 sight = (base - eye) / max(d, 1e-3);
    const float2 aside = float2(-sight.y, sight.x);
    const float push = (dot(across.xz, aside) >= 0.0 ? 1.0 : -1.0) * abs(dot(across.xz, sight)) *
                       (kTurnToEye * smoothstep(allStand * 0.5, allStand * 1.5, d));
    const float2 faced = across.xz + aside * push;
    across = float3(faced.x, 0.0, faced.y) * rsqrt(max(dot(faced, faced), 1e-6));
    const float clumpTall = 0.75 + 0.5 * ByteOf(tuftBits.x, 2u);
    const float clumpShade = ByteOf(tuftBits.y, 0u);
    // Snow lying on the ground (the scene's weather) buries the blades: as
    // it deepens they stand less far out of it, and in deep snow hardly at
    // all.
    const float snow = uWeathered >= 2 ? saturate(uWeather.y) : 0.0;
    const float buried = 1.0 - 0.8 * saturate(snow * 1.2);
    const float tall = uParams.z * ringTall * clumpTall * (0.7 + 0.3 * r2) * (0.6 + 0.8 * patch) * (0.55 + 0.45 * grows) * buried *
                       lerp(kComingTall, 1.0, coming);
    const float wide = uColor.a * 0.3 * ringWide * (0.8 + 0.4 * r3) * coming;
    const float3 root = foot;

    // The wind: gusts rolling across the field with the air, as far as it
    // has moved (uWind.zw), from the noise fixed to the ground; smaller ones
    // rolling through them; and a little flutter of each blade. A wind that
    // turns changes only the way they roll. (Gusts laid along the wind
    // turned with it about the world's middle: far from it, the whole field
    // jumped as it turned.) Two reads, where waves of sines cost more.
    const float2 windWay = uColor.rg * 2.0 - 1.0;
    const float2 air = base - uWind.zw;
    const float wave = uTexture3.SampleLevel(uTexture3Sampler, air * (1.0 / kNoiseRepeat), 0.0).g;
    const float2 shortAt = (air * kShortScale + kShortWay * (uTime * kShortSpeed)) * (1.0 / kNoiseRepeat);
    const float wave2 = uTexture3.SampleLevel(uTexture3Sampler, shortAt, 0.0).b;
    const float gust = wave * 0.75 + wave2 * 0.25;
    const float sway = uColor.b * (0.15 + 0.85 * gust * gust) + 0.04 * sin(uTime * 3.7 + r3 * kTwoPi);
    const float bend = up * along * tall;
    const float lean = 0.15 + 0.35 * r3;
    float3 position = root + float3(0.0, up * tall * (1.0 - 0.3 * along * (sway + lean * 0.5)), 0.0) +
                      across * (sideOf * halfWidth * wide * (1.0 - up * along)) + outward * (bend * lean) +
                      float3(windWay.x, 0.0, windWay.y) * (bend * sway * 1.2);

    o.clip = mul(uMvp, float4(position, 1.0));
    const float3 world = position + origin;

    // Lit at the corner: a root as the ground is, straight up; a tip from a
    // normal leaning up and out of the tuft, so the field takes the light as
    // a soft carpet does.
    const float3 leaning = normalize(float3(0.0, 0.85, 0.0) + outward * 0.3 + float3(windWay.x, 0.0, windWay.y) * (0.3 * sway));
    // One that is coming is lit as the ground is, as it is coloured.
    const float3 normal = up > 0.5 ? normalize(lerp(float3(0.0, 1.0, 0.0), leaning, coming)) : float3(0.0, 1.0, 0.0);
    // Shadows and the clouds' shade as the ground under the blade has them:
    // read once a corner at the root, a little above it, so the whole blade
    // and the ground round it are in or out of a shadow together.
    half3 light = half3(1.0h, 1.0h, 1.0h);
    half3 sunlight = half3(0.0h, 0.0h, 0.0h);
    if (uShading != 0)
    {
        float3 open, sun, shaded0, shaded1;
        LightPieces(world, normal, open, sun, shaded0, shaded1);
        const float3 rootWorld = root + origin + float3(0.0, 0.1, 0.0);
        const float clouds = CloudShadeAt(rootWorld);
        const float2 reach = ShadowsAtUnder(clouds, shaded0, shaded1, rootWorld);
        sunlight = half3(sun * clouds + shaded0 * reach.x + shaded1 * reach.y);
        light = min(half3(open) + sunlight, half(2.0));
    }

    // The ground's colour at the root, a little darker where the blades
    // shade it, and bright, a little yellow, at the tip; each tip its own
    // shade, one in twenty dry. Where a wave bends the blades their tips
    // catch the sun and the wave shows as a lighter band, as a field's does.
    // Colours in half, the place in float.
    const half3 tipColour = lerp(ground * half(1.35),
                                 half3(0.78h, 0.86h, 0.36h) * (dot(ground, half3(0.4h, 0.5h, 0.1h)) * half(1.9)), half(0.35));
    const half shade = half((0.86 + 0.16 * clumpShade + 0.12 * r2) * (up > 0.75 ? 1.0 : kMiddleShade));
    half3 colour = upper > 0.5 ? lerp(tipColour * shade, ground, half(intoGround)) : ground * half(0.9);
    const half dry = half(step(0.95, r3) * up);
    colour = lerp(colour, half3(0.726h, 0.66h, 0.374h), dry * half(0.7));
    if (snow > 0.0)
    {
        // The root white with the snow round it, as terrain.shader's ground
        // is (SnowOn on level ground); the tips stay green in light snow and
        // whiten only as it deepens.
        const half settled = half((up > 0.5 ? saturate(snow * 1.2) * 0.6 : saturate(snow * 4.0)) * uWeather.w);
        colour = lerp(colour, half3(uSnowWhite), settled);
    }
    o.colour = colour * light + tipColour * sunlight * half(up * up * gust * 0.35 * uColor.b);

    // The haze between the eye and the corner, as on every mesh.
    if (uHazed != 0 && uHaze.a > 0.0)
    {
        const float3 sight = world - uEye;
        const float distance = length(sight);
        const float amount = 1.0 - exp(-uHaze.a * distance);
        half sunward = half(saturate(dot(sight, uHazeToward) / max(distance, 1e-6)));
        sunward *= sunward;
        sunward *= sunward;
        o.haze = half4(lerp(half3(uHaze.rgb), half3(uHazeSun), sunward) * half(amount), half(amount));
    }
    return o;
}

float4 GrassPixel(Blade i)
{
    half3 seen = i.colour * (half(1.0) - i.haze.a) + i.haze.rgb;
    if (uGraded != 0)
    {
        seen = seen * half(uGrade.a) + (dot(seen, half3(uGrade.rgb)) + half(uGradeLift));
    }
    return float4(seen, 1.0);
}
