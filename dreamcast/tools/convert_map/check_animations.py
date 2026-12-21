"""The animations plug-in's checker: every encoded animation decoded back
(animation_codec.Decoder, the reference the C decoder matches) frame by
frame and compared with the Xbox frames it replaces.

For each animation, the worst error over its frames and channels:
- rotation: the angle between the Xbox quaternion and the decoded one;
- translation: the largest difference of a component, in world units
  (a world unit is 10 feet);
- scale: the largest difference.
It also reads every frame in a random order, which the game does for
aiming and overlay animations (seeks back and across segments), and checks
that it gets the same bytes as reading forward.
"""

import math
import random
import struct

from . import animation_codec as codec
from . import container, xbox_animations
from .plugins import animations as plugin
from .xbox_map import XboxMap

ROTATION_LIMIT_DEGREES = 0.25
TRANSLATION_LIMIT = 0.004        # world units: about 1.2 cm


def frame_errors(reference: bytes, decoded: bytes, channels: list) -> tuple:
    rotation = translation = scale = 0.0
    at = 0
    for kind, _ in channels:
        if kind == xbox_animations.ROTATION:
            a = struct.unpack_from("<4h", reference, at)
            b = struct.unpack_from("<4h", decoded, at)
            la = math.sqrt(sum(c * c for c in a)) or 1.0
            lb = math.sqrt(sum(c * c for c in b)) or 1.0
            dot = min(1.0, abs(sum(x * y for x, y in zip(a, b))) / (la * lb))
            rotation = max(rotation, 2.0 * math.degrees(math.acos(dot)))
        elif kind == xbox_animations.TRANSLATION:
            a = struct.unpack_from("<3f", reference, at)
            b = struct.unpack_from("<3f", decoded, at)
            translation = max(translation, max(abs(x - y) for x, y in zip(a, b)))
        else:
            a = struct.unpack_from("<f", reference, at)[0]
            b = struct.unpack_from("<f", decoded, at)[0]
            scale = max(scale, abs(a - b))
        at += xbox_animations.CHANNEL_SIZES[kind]
    return rotation, translation, scale


def check(options) -> int:
    xmap = XboxMap(options.source)
    found = container.read(options.container.read_bytes())
    if found.tag_checksum != xmap.tag_checksum:
        print("the container was made from another map")
        return 1
    section = found.sections.get(plugin.Animations.section_id)
    if section is None:
        print("no animations section")
        return 1
    by_key = {(a.tag_index, a.index): a for a in xbox_animations.animations_of(xmap)}
    rows, failures = [], 0
    generator = random.Random(1)
    for tag_index, salt, animation_index, frames, blob in plugin.records_of(section.payload):
        animation = by_key.get((tag_index, animation_index))
        if animation is None or animation.tag_datum >> 16 != salt or animation.frame_count != frames:
            print(f"record for tag {tag_index} animation {animation_index}: no such animation in the map")
            failures += 1
            continue
        decoder = codec.Decoder(blob)
        worst = [0.0, 0.0, 0.0]
        forward = []
        for frame in range(animation.frame_count):
            decoded = decoder.frame_bytes(frame)
            forward.append(decoded)
            if len(decoded) != animation.frame_size:
                print(f"{animation.tag_name} {animation.name}: frame {frame} decodes to {len(decoded)} bytes")
                failures += 1
                break
            errors = frame_errors(xbox_animations.frame_bytes(xmap, animation, frame), decoded, animation.channels)
            worst = [max(w, e) for w, e in zip(worst, errors)]
        order = list(range(animation.frame_count))
        generator.shuffle(order)
        seeker = codec.Decoder(blob)
        if any(seeker.frame_bytes(frame) != forward[frame] for frame in order):
            print(f"{animation.tag_name} {animation.name}: a frame read out of order differs from read forward")
            failures += 1
        if worst[0] > ROTATION_LIMIT_DEGREES or worst[1] > TRANSLATION_LIMIT:
            failures += 1
        rows.append((animation, len(blob), worst))

    rows.sort(key=lambda row: -row[2][0])
    print(f"{'rotation':>9} {'transl.':>9} {'scale':>8} {'frames':>6} {'bytes':>7} {'ratio':>6}  animation")
    for animation, size, worst in rows[:options.worst]:
        xbox = animation.frame_count * animation.frame_size
        print(f"{worst[0]:8.4f}d {worst[1]:9.6f} {worst[2]:8.6f} {animation.frame_count:6} {size:7} {xbox / size:6.2f}  "
              f"{animation.tag_name.split(chr(92))[-1]} {animation.name}")
    xbox = sum(r[0].frame_count * r[0].frame_size for r in rows)
    encoded = sum(r[1] for r in rows)
    rotations = sorted(r[2][0] for r in rows)
    translations = sorted(r[2][1] for r in rows)
    print()
    print(f"{len(rows)} animations: Xbox frames {xbox:,} bytes, encoded {encoded:,} ({xbox / max(encoded, 1):.2f}x)")
    if rows:
        print(f"worst rotation error {rotations[-1]:.4f} deg (median of animations' worst {rotations[len(rows) // 2]:.4f}); "
              f"worst translation error {translations[-1]:.6f} world units "
              f"(median {translations[len(rows) // 2]:.6f})")
    print(f"limits: rotation {ROTATION_LIMIT_DEGREES} deg, translation {TRANSLATION_LIMIT} world units; "
          f"{failures} failures")
    return 1 if failures else 0
