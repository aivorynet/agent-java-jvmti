# Contributing to AIVory Monitor Java JVMTI Agent

Thank you for your interest in contributing to the AIVory Monitor Java JVMTI Agent. Contributions of all kinds are welcome -- bug reports, feature requests, documentation improvements, and code changes.

## How to Contribute

- **Bug reports**: Open an issue at [GitHub Issues](https://github.com/aivorynet/agent-java-jvmti/issues) with a clear description, steps to reproduce, and your environment details (JDK version, OS, architecture).
- **Feature requests**: Open an issue describing the use case and proposed behavior.
- **Pull requests**: See the Pull Request Process below.

## Development Setup

### Prerequisites

- JDK 17 or later (with JVMTI headers)
- CMake 3.16 or later
- C/C++ compiler (GCC, Clang, or MSVC)

### Build and Test

```bash
cd monitor-agents/agent-java-jvmti
cmake -B build
cmake --build build
```

The JVMTI headers are typically located at `$JAVA_HOME/include`. Ensure `JAVA_HOME` is set before building.

### Running the Agent

```bash
java -agentpath:build/libaivory-jvmti.so -jar your-app.jar
```

## Coding Standards

- Follow the existing code style in the repository.
- Write tests for all new features and bug fixes.
- All native code must be memory-safe -- avoid leaks and use proper JVMTI deallocation.
- Ensure cross-platform compatibility (Linux, macOS, Windows) where possible.
- Keep JNI interactions minimal and well-documented.

## Pull Request Process

1. Fork the repository and create a feature branch from `main`.
2. Make your changes and write tests.
3. Ensure the build succeeds on your platform (`cmake -B build && cmake --build build`).
4. Submit a pull request on [GitHub](https://github.com/aivorynet/agent-java-jvmti) or GitLab.
5. All pull requests require at least one review before merge.

## Reporting Bugs

Use [GitHub Issues](https://github.com/aivorynet/agent-java-jvmti/issues). Include:

- Java version, OS, and architecture
- Agent version
- Crash logs or error output
- Minimal reproduction steps

## Security

Do not open public issues for security vulnerabilities. Report them to **security@aivory.net**. See [SECURITY.md](SECURITY.md) for details.

## License

By contributing, you agree that your contributions will be licensed under the [MIT License](LICENSE).
