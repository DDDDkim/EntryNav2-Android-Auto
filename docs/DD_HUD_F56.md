# Experimental DD_HUD guidance for a navigation-less MINI F56

This is a review branch for Jiraiya43, not a production release. The owner tested
earlier DD_HUD prototypes on a 2022 MINI John Cooper Works (F56, factory HUD and
digital cluster, EntryNav2 firmware 202111011321, navigation variant 0).
The car displayed live turn arrows and distances. Rendering was not perfect.

## Source and base

The native DD_HUD 1.0.0-rc.7 source was originally ported to upstream
v1.2.0-rc.10. This branch carries its native HUD changes onto the fork's
1.2.0-rc.11 base (dfa359d6b764cf4be891a8a8f3f2466e011aabfe),
preserving unrelated upstream changes. Only source and font licences are
shared; the private Android installer, SSH credentials, compiled binaries,
vehicle logs, and generated HMI archives are not included. The upstream
PolyForm Noncommercial licence remains in LICENSE.md. The generated Roboto and
Noto Sans CJK KR glyph data is OFL-1.1; see Roboto-OFL.txt and
NotoSansCJK-copyright.txt. The offline generator is tools/generate-hud-font.py.

## Why this approach

On the car without factory navigation, the original MOST path discovered the
HUD terminal (0x82/00) but the field-size requests returned 0x41 (not
available); it could not obtain any of six sizes after three rounds. The
log alone does not prove why the requests failed. The stock navigation
configuration is not available on this car.

The experimental path pairs the Android Auto manoeuvre and position messages
(0x8006/0x8007), checks for another navigation service, registers the navigation
function block 0x52/00, answers display configuration, and establishes the
packet transport. It creates five named display objects (TopFrame, Distance,
Unit, ComingStreet and 1.GuidingIcon) and checks the 120x72 image area. Only
after the expected acknowledgements does it present guidance. It tracks and
releases its own objects rather than modifying cluster firmware.

- Opt-in only: DD_HUD menu checkbox, limited to the known MINI F56 firmware
  and no factory navigation. Existing guidance is left alone when off.
- Peer and planner: platform/f56_live_peer.* and platform/f56_live_plan.*.
- Layout, glyphs and parsing: platform/f56_rich_layout.hpp and related f56
  headers. The diagnostic paths are retained for source comparison.
- HMI menu and service hook: hmiapp/entry_aa_app.cpp, EntryAad.xml, rhmi_ids.hpp,
  platform/main.cpp, platform/service_app.*, service_contract.hpp.
- MOST registration/packet flush: platform/vmost_client.* and evo_knob.hpp.

## Validation and limitations

Fresh host tests of the rc.11-based port in this branch:

```sh
make test-f56-host
make test-f56-peer-host
```

Both passed. They simulate the planner and transport, not the physical display.
An earlier prototype was confirmed in the owner's car. The rc.10 port had
host tests but no confirmed in-car result in the available records; this
rc.11-based source port has not been tested on the car or built against its
ARM firmware libraries. Do not treat the branch as a firmware release.

In prior vehicle testing, an image update could require many polygons and
packets, and partial redraws or a blank interval were possible. Acknowledged
visibility does not prove the full drawing reached the HUD. Lane guidance
remains unverified with Naver Map (the logged samples contained no lane fields).
The setup changes were tested together, so the logs do not establish which
individual change was sufficient to resolve the original refusal.

The existing project licence and experimental-software disclaimer apply. No
changes to the cluster firmware or factory navigation coding are required.
