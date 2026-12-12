# Cinder Crown in battle Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Deliver an isolated playable Windows build from c7ea458 using the approved Cinder Crown art with all dragon actions.
**Architecture:** Generate the actual Blender figure as articulated meshes and sample the authored motion in the existing creature paths. Preserve the battlefield simulation, timing, altitude and spell sockets. Retain the current staged content and baseline application session policy.
**Tech Stack:** Blender 3.0.1, Unreal 5.8 C++, MSVC.
**Spec:** Approved Cinder Crown prototype and request to include takeoff, flight and all animations.

## Global Constraints
Do not edit other worktrees, ice and lizard models, simulation, saves, online checks or older packages. Preserve local staged content.
## Review Focus
Static or missing wings, flipped normals, ground contact, pose discontinuities and corpse/revival when a dragon changes state.
## Tasks
- [ ] Generate mesh data and build the actual instanced section meshes in RegimentBattleField.cpp including fallen dragon. Match the art and validate counts, normals and sizes.
- [ ] In RegimentFantasyCreatures.cpp adapt original clips to the game, handling idle, walk, takeoff/landing, flight, climb/glide, attack and windup. Keep launch aligned. Check finite poses and existing test expectations.
- [ ] Build and verify Windows Shipping using a reproducible local delta on the verified staged master. Run a focused game check. No publishing.
