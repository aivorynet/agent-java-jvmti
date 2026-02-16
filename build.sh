#!/bin/bash
# Build script for AIVory JVMTI Agent (Linux/macOS)

set -e

if [ -z "$JAVA_HOME" ]; then
    echo "ERROR: JAVA_HOME is not set"
    echo "Set JAVA_HOME to your JDK installation, e.g.:"
    echo "  export JAVA_HOME=/usr/lib/jvm/java-17-openjdk"
    exit 1
fi

echo "Building AIVory JVMTI Agent..."
echo "JAVA_HOME: $JAVA_HOME"

# Create output directory
mkdir -p build

# Detect OS
case "$(uname -s)" in
    Linux*)
        PLATFORM=linux
        OUTPUT=build/libaivory_jvmti.so
        ;;
    Darwin*)
        PLATFORM=darwin
        OUTPUT=build/libaivory_jvmti.dylib
        ;;
    *)
        echo "ERROR: Unsupported platform: $(uname -s)"
        exit 1
        ;;
esac

echo "Platform: $PLATFORM"

# Compile
gcc -shared -fPIC -O2 \
    -I"$JAVA_HOME/include" \
    -I"$JAVA_HOME/include/$PLATFORM" \
    -o "$OUTPUT" \
    src/aivory_jvmti.c

echo "SUCCESS: Built $OUTPUT"
echo ""
echo "Usage:"
echo "  java -agentpath:$OUTPUT=debug -javaagent:aivory-agent.jar -jar app.jar"
