# Changelog

All notable changes to the AIVory JVMTI Agent will be documented in this file.

This project adheres to [Semantic Versioning](https://semver.org/).

## [0.1.1] - 2026-02-27

### Changed
- Updated WebSocket endpoint to `wss://api.aivory.net/monitor/agent`

## [0.1.0] - 2026-02-16

### Added
- Native JVMTI agent for full debugger-level local variable capture
- GetLocalVariableTable and GetLocal* JVMTI function integration
- JNI callback bridge to Java agent via JVMTICallback.onException()
- Cross-platform build support (Linux, macOS, Windows)
- CMake build system with shared and static library targets
- Internal Java/JDK class filtering to reduce overhead
- Same-instance deduplication during exception propagation
- Debug logging mode
