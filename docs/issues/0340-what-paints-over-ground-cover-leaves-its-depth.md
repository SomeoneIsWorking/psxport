---
id: 0340
title: What paints over ground cover leaves the cover's depth, and shows through the ground after it
status: resolved
created: 2026-12-31
updated: 2026-12-31
---
# 0340 - What paints over ground cover leaves the cover's depth, and shows through the ground after it

With Spyro's added grass on, gems, breakable objects and parts of Spyro behind a hill or a bank showed through the ground, in the shape of the
blades (psx-spyro issue 0298, a player's report).

## Cause

A blade leaves its depth. A draw in slot order, or a Model the guest sorts nearer than it lies, paints over the blade and leaves that depth.
The ground the game draws after it, nearer than the hidden object, then fails the depth test there and does not cover it.

## Fix

What paints over cover takes the cover's depth away with its colour (`slotUncover`, `modelUncover` in `RecordRasterizer`). A blend leaves it, as
the cover is seen through it.

Seen in Spyro 2's Summer Forest and Colossus, old and new from the same saved moments: a gem and a creature behind a hill and Spyro's tail
under the bank no longer show; what is seen without the grass is seen with it.
