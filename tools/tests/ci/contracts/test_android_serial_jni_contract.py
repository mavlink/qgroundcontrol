"""AndroidSerial's C++ and the Java it calls agree on the names JNI binds and the values they share.

Both sides build with a mismatch. For a method or field, C++ only logs "Java method not found",
"Java field not found" or "Failed to register native methods for" at runtime. A result code or
resource error reason that Java numbers differently reaches C++ as another one, a result code
outside the range C++ checks reaches it as a plain failure, and C++ truncates a read that is
larger than the payload it accepts. A flow control or control line that the two sides number
differently reaches the other side as another one, C++ takes a stable port name for a device node
unless it starts as C++ expects, and a number for data bits, stop bits or parity that is not the
USB serial library's sets the port up as something else.
"""

from __future__ import annotations

import textwrap

import pytest

from ..._helpers import REPO_ROOT
from ._jni_contract import (
    CPP_FIELD,
    CPP_METHOD,
    binding_problems,
    control_line_problems,
    cpp_array,
    cpp_declarations,
    cpp_enumerators,
    cpp_handwritten_methods,
    cpp_natives,
    cpp_switch_values,
    field_problems,
    flow_control_problems,
    java_int_constants,
    java_library_constants,
    java_methods,
    java_switch_codes,
    read_buffer_problems,
    result_range_problems,
    serial_parameter_problems,
    shared_value_problems,
    stable_name_prefix_problems,
    string_constant,
)

# ci-scripts.yml checks these files out and runs when one changes (test_ci_scripts_workflow.py).
CPP_SOURCE = "src/Android/Serial/AndroidSerialJni.cc"
CPP_HEADER = "src/Android/Serial/AndroidSerialJni.h"
CPP_PORT_HEADER = "src/Android/Serial/AndroidSerialPort.h"
CPP_PORT_INFO_SOURCE = "src/Android/Serial/AndroidSerialPortInfo.cc"
JAVA_SOURCE = "android/src/org/mavlink/qgroundcontrol/serial/QGCUsbSerialManager.java"
READER_SOURCE = "android/src/org/mavlink/qgroundcontrol/serial/QGCUsbSerialReader.java"
PORT_INFO_SOURCE = "android/src/org/mavlink/qgroundcontrol/serial/QGCUsbSerialPortInfo.java"
PORT_NAME_SOURCE = "android/src/org/mavlink/qgroundcontrol/serial/QGCUsbSerialPortName.java"
RESOURCE_ERROR_SOURCE = (
    "android/src/org/mavlink/qgroundcontrol/serial/QGCUsbSerialResourceError.java"
)
RESULT_SOURCE = "android/src/org/mavlink/qgroundcontrol/serial/QGCUsbSerialResult.java"
LIBRARY_TEST_SOURCE = (
    "android/src/test/java/org/mavlink/qgroundcontrol/serial/QGCUsbSerialLibraryContractTest.java"
)


def test_cpp_and_java_agree_on_the_usb_serial_jni_methods() -> None:
    problems = binding_problems(
        (REPO_ROOT / CPP_SOURCE).read_text(encoding="utf-8"),
        (REPO_ROOT / JAVA_SOURCE).read_text(encoding="utf-8"),
    )
    assert not problems, f"{CPP_SOURCE} and {JAVA_SOURCE} disagree:\n" + "\n".join(problems)


def test_cpp_and_java_agree_on_the_usb_serial_port_info_fields() -> None:
    problems = field_problems(
        (REPO_ROOT / CPP_SOURCE).read_text(encoding="utf-8"),
        (REPO_ROOT / PORT_INFO_SOURCE).read_text(encoding="utf-8"),
    )
    assert not problems, f"{CPP_SOURCE} and {PORT_INFO_SOURCE} disagree:\n" + "\n".join(problems)


def test_cpp_and_java_agree_on_the_usb_serial_result_codes() -> None:
    problems = shared_value_problems(
        (REPO_ROOT / CPP_HEADER).read_text(encoding="utf-8"),
        "Result",
        (REPO_ROOT / RESULT_SOURCE).read_text(encoding="utf-8"),
    )
    assert not problems, f"{CPP_HEADER} and {RESULT_SOURCE} disagree:\n" + "\n".join(problems)


def test_cpp_takes_every_usb_serial_result_code_from_java() -> None:
    problems = result_range_problems(
        (REPO_ROOT / CPP_SOURCE).read_text(encoding="utf-8"),
        (REPO_ROOT / CPP_HEADER).read_text(encoding="utf-8"),
    )
    assert not problems, f"{CPP_SOURCE} and {CPP_HEADER} disagree:\n" + "\n".join(problems)


def test_cpp_and_java_agree_on_the_usb_serial_resource_error_reasons() -> None:
    problems = shared_value_problems(
        (REPO_ROOT / CPP_HEADER).read_text(encoding="utf-8"),
        "ResourceErrorReason",
        (REPO_ROOT / RESOURCE_ERROR_SOURCE).read_text(encoding="utf-8"),
    )
    assert not problems, f"{CPP_HEADER} and {RESOURCE_ERROR_SOURCE} disagree:\n" + "\n".join(
        problems
    )


def test_java_usb_serial_read_buffer_fits_the_payload_cpp_accepts() -> None:
    problems = read_buffer_problems(
        (REPO_ROOT / CPP_SOURCE).read_text(encoding="utf-8"),
        (REPO_ROOT / READER_SOURCE).read_text(encoding="utf-8"),
    )
    assert not problems, f"{CPP_SOURCE} and {READER_SOURCE} disagree:\n" + "\n".join(problems)


def test_cpp_and_java_agree_on_the_usb_serial_flow_control_codes() -> None:
    problems = flow_control_problems(
        (REPO_ROOT / CPP_HEADER).read_text(encoding="utf-8"),
        (REPO_ROOT / JAVA_SOURCE).read_text(encoding="utf-8"),
    )
    assert not problems, f"{CPP_HEADER} and {JAVA_SOURCE} disagree:\n" + "\n".join(problems)


def test_cpp_and_java_agree_on_the_usb_serial_control_line_codes() -> None:
    problems = control_line_problems(
        (REPO_ROOT / CPP_SOURCE).read_text(encoding="utf-8"),
        (REPO_ROOT / JAVA_SOURCE).read_text(encoding="utf-8"),
    )
    assert not problems, f"{CPP_SOURCE} and {JAVA_SOURCE} disagree:\n" + "\n".join(problems)


def test_cpp_and_java_agree_on_the_prefix_of_a_stable_usb_serial_port_name() -> None:
    problems = stable_name_prefix_problems(
        (REPO_ROOT / CPP_PORT_INFO_SOURCE).read_text(encoding="utf-8"),
        (REPO_ROOT / PORT_NAME_SOURCE).read_text(encoding="utf-8"),
    )
    assert not problems, f"{CPP_PORT_INFO_SOURCE} and {PORT_NAME_SOURCE} disagree:\n" + "\n".join(
        problems
    )


def test_cpp_sends_the_usb_serial_librarys_numbers_for_data_bits_stop_bits_and_parity() -> None:
    problems = serial_parameter_problems(
        (REPO_ROOT / CPP_SOURCE).read_text(encoding="utf-8"),
        (REPO_ROOT / CPP_PORT_HEADER).read_text(encoding="utf-8"),
        (REPO_ROOT / LIBRARY_TEST_SOURCE).read_text(encoding="utf-8"),
    )
    assert not problems, (
        f"{CPP_SOURCE}, with {CPP_PORT_HEADER}, and {LIBRARY_TEST_SOURCE} disagree:\n"
        + "\n".join(problems)
    )


_SERIAL = "Lorg/mavlink/qgroundcontrol/serial/"
# Declarations wrap as clang-format and the Java sources wrap them.
_CPP = textwrap.dedent("""\
    Q_DECLARE_JNI_CLASS(QGCUsbSerialPortInfo,
                        "org/mavlink/qgroundcontrol/serial/QGCUsbSerialPortInfo")

    template <typename Ret, typename... Args>
    struct JavaMethod : JavaBinding<jmethodID>
    {
        static constexpr auto kSignature = QtJniTypes::methodSignature<Ret, Args...>();
    };

    struct JniMethodCache
    {
        JavaMethod<QtJniTypes::QGCUsbSerialPortInfo[]> availablePorts{"availablePorts"};
        JavaMethod<jint, jstring, jlong> open{"open"};
        JavaMethod<jbyteArray, jint, jint, jint> read{"read"};
        // JavaMethod<void> removed{"removed"};
        JavaMethod<jint, jint>
            getDataTerminalReadySupport{"getDataTerminalReadySupport"};
    };

    static bool callJavaBool(const JavaMethod<jboolean, jlong>& method, PortHandle handle);

    static jboolean jniDeviceNewData(JNIEnv* env, jclass javaClass, jlong token, jbyteArray data);
    // static void jniRemoved(JNIEnv* env, jclass javaClass);
    static void jniDeviceResourceError(JNIEnv* env, jclass javaClass, jlong token, jint reason,
                                       jstring detail);
    Q_DECLARE_JNI_NATIVE_METHOD_IN_CURRENT_SCOPE(jniDeviceNewData, nativeDeviceNewData)
    Q_DECLARE_JNI_NATIVE_METHOD_IN_CURRENT_SCOPE(jniDeviceResourceError,
                                                 nativeDeviceResourceError)

    void setNativeMethods()
    {
        const JNINativeMethod javaMethods[]{
            Q_JNI_NATIVE_SCOPED_METHOD(jniDeviceNewData, AndroidSerial),
            // Q_JNI_NATIVE_SCOPED_METHOD(jniRemoved, AndroidSerial),
            Q_JNI_NATIVE_SCOPED_METHOD(jniDeviceResourceError, AndroidSerial),
        };
    }

    static jboolean jniDeviceNewData(JNIEnv* env, jclass, jlong token, jbyteArray data)
    {
        return deliverNewData(token, data);
    }

    static void jniDeviceResourceError(JNIEnv*, jclass, jlong token, jint reason, jstring detail)
    {
    }
    """)
_JAVA = textwrap.dedent("""\
    package org.mavlink.qgroundcontrol.serial;

    import android.content.Context;

    public final class QGCUsbSerialManager {
        private static native boolean nativeDeviceNewData(long token, byte[] data);
        private static native void nativeDeviceResourceError(long token, int reason, String detail);

        /** Not bound from C++, unlike {@code public static int stale(int portId)}. */
        public static void initialize(final Context context) {}

        public static QGCUsbSerialPortInfo[] availablePorts() {
            return sDevices.availablePorts();
        }

        public static int open(final String deviceName, final long token) {
            return findPort(deviceName, token);
        }

        public static byte[] read(final int portId, final int length,
                                  final int timeoutMs) {
            return NO_DATA;
        }

        public static int getDataTerminalReadySupport(final int portId) {
            return 1;
        }
    }
    """)


def test_agreeing_sources_have_no_problems() -> None:
    assert cpp_declarations(_CPP, CPP_METHOD) == [
        (
            "availablePorts",
            "availablePorts",
            "()[Lorg/mavlink/qgroundcontrol/serial/QGCUsbSerialPortInfo;",
        ),
        ("open", "open", "(Ljava/lang/String;J)I"),
        ("read", "read", "(III)[B"),
        ("getDataTerminalReadySupport", "getDataTerminalReadySupport", "(I)I"),
    ]
    assert cpp_handwritten_methods(_CPP, native=False) == []
    assert cpp_handwritten_methods(_CPP, native=True) == []
    assert cpp_natives(_CPP) == [
        ("nativeDeviceNewData", "(J[B)Z"),
        ("nativeDeviceResourceError", "(JILjava/lang/String;)V"),
    ]
    assert binding_problems(_CPP, _JAVA) == []


@pytest.mark.parametrize(
    ("cpp", "java", "problem"),
    [
        pytest.param(
            _CPP.replace("JavaMethod<jint, jstring, jlong> open", "JavaMethod<jint, jstring> open"),
            _JAVA,
            "open: C++ binds (Ljava/lang/String;)I, but Java declares public static "
            "(Ljava/lang/String;J)I",
            id="missing-argument",
        ),
        pytest.param(
            _CPP.replace("<jint, jstring, jlong> open", "<jint, jstring, jint> open"),
            _JAVA,
            "open: C++ binds (Ljava/lang/String;I)I, but Java declares public static "
            "(Ljava/lang/String;J)I",
            id="mismatched-argument-type",
        ),
        pytest.param(
            _CPP.replace("<jint, jstring, jlong> open", "<jint, QString, qint64> open"),
            _JAVA,
            "open: C++ binds <unknown C++ type 'QString'>, but Java declares public static "
            "(Ljava/lang/String;J)I",
            id="unknown-cpp-type-of-a-method",
        ),
        pytest.param(
            # Qt derives an array of java.lang.Object from it, which Java does not return.
            _CPP.replace("QtJniTypes::QGCUsbSerialPortInfo[]", "jobjectArray"),
            _JAVA,
            "availablePorts: C++ binds ()[Ljava/lang/Object;, but Java declares public static "
            f"()[{_SERIAL}QGCUsbSerialPortInfo;",
            id="array-of-no-class",
        ),
        pytest.param(
            _CPP.replace("serial/QGCUsbSerialPortInfo", "QGCUsbSerialPortInfo"),
            _JAVA,
            "availablePorts: C++ binds ()[Lorg/mavlink/qgroundcontrol/QGCUsbSerialPortInfo;, but "
            f"Java declares public static ()[{_SERIAL}QGCUsbSerialPortInfo;",
            id="mismatched-class",
        ),
        pytest.param(
            _CPP.replace(
                "Q_DECLARE_JNI_CLASS(QGCUsbSerialPortInfo,", "Q_DECLARE_JNI_CLASS(PortInfo,"
            ),
            _JAVA,
            "availablePorts: C++ binds <unknown C++ type 'QtJniTypes::QGCUsbSerialPortInfo'>, but "
            f"Java declares public static ()[{_SERIAL}QGCUsbSerialPortInfo;",
            id="undeclared-class",
        ),
        pytest.param(
            _CPP.replace('open{"open"}', 'close{"open"}'),
            _JAVA,
            "close: C++ declares it for the Java method open, so what uses close gets open",
            id="declaration-named-for-another-method",
        ),
        pytest.param(
            _CPP
            + 'const MethodDef defs[] = {{&s_methods.open, "open", "(Ljava/lang/String;J)I"}};\n',
            _JAVA,
            "open: C++ binds the JNI signature (Ljava/lang/String;J)I written by hand, so nothing "
            "checks it against the arguments of its calls",
            id="handwritten-method-signature",
        ),
        pytest.param(
            _CPP,
            _JAVA.replace("public static byte[] read(", "public static byte[] readBytes("),
            "read: C++ binds (III)[B, but Java declares no public static method of that name",
            id="missing-java-method",
        ),
        pytest.param(
            _CPP,
            _JAVA.replace("public static byte[] read(", "static byte[] read("),
            "read: C++ binds (III)[B, but Java declares no public static method of that name",
            id="java-method-not-public",
        ),
        pytest.param(
            _CPP.replace("Q_JNI_NATIVE_SCOPED_METHOD(jniDeviceNewData, AndroidSerial),", "", 1),
            _JAVA,
            "nativeDeviceNewData: Java declares native (J[B)Z, but C++ does not register it, so "
            "its first call throws UnsatisfiedLinkError",
            id="unregistered-native",
        ),
        pytest.param(
            _CPP.replace("jlong token, jbyteArray data", "jlong token, jstring data"),
            _JAVA,
            "nativeDeviceNewData: C++ registers (JLjava/lang/String;)Z, but Java declares native "
            "(J[B)Z",
            id="mismatched-native-parameter",
        ),
        pytest.param(
            _CPP.replace("static jboolean jniDeviceNewData(", "static void jniDeviceNewData("),
            _JAVA,
            "nativeDeviceNewData: C++ registers (J[B)V, but Java declares native (J[B)Z",
            id="mismatched-native-return",
        ),
        pytest.param(
            _CPP.replace(
                "jlong token, jbyteArray data", "jlong token, jbyteArray data, jint length", 1
            ),
            _JAVA,
            "nativeDeviceNewData: C++ registers (J[B)Z, (J[BI)Z, but Java declares native (J[B)Z",
            id="native-declarations-differ",
        ),
        pytest.param(
            _CPP.replace("jstring detail", "QString detail"),
            _JAVA,
            "nativeDeviceResourceError: C++ registers <unknown C++ type 'QString'>, but Java "
            "declares native (JILjava/lang/String;)V",
            id="unknown-cpp-type",
        ),
        pytest.param(
            _CPP.replace("static jboolean jniDeviceNewData(", "static jboolean jniNewData("),
            _JAVA,
            "nativeDeviceNewData: C++ registers <no C++ function jniDeviceNewData(JNIEnv*, jclass, "
            "...)>, but Java declares native (J[B)Z",
            id="native-function-not-found",
        ),
        pytest.param(
            _CPP.replace(
                "Q_JNI_NATIVE_SCOPED_METHOD(jniDeviceNewData, AndroidSerial),",
                '{"nativeDeviceNewData", "(J[B)Z", reinterpret_cast<void*>(jniDeviceNewData)},',
                1,
            ),
            _JAVA,
            "nativeDeviceNewData: C++ registers the JNI signature (J[B)Z written by hand, so "
            "nothing checks it against the parameters of its function",
            id="handwritten-native-signature",
        ),
        pytest.param(
            _CPP,
            _JAVA.replace("long token, byte[] data", "long token, String data"),
            "nativeDeviceNewData: C++ registers (J[B)Z, but Java declares native "
            "(JLjava/lang/String;)Z",
            id="mismatched-native-signature",
        ),
        pytest.param(
            _CPP,
            _JAVA.replace("native boolean nativeDeviceNewData", "native void nativeDeviceNewData"),
            "nativeDeviceNewData: C++ registers (J[B)Z, but Java declares native (J[B)V",
            id="mismatched-native-return-in-java",
        ),
        pytest.param(
            _CPP,
            _JAVA.replace("native boolean nativeDeviceNewData", "boolean nativeDeviceNewData"),
            "nativeDeviceNewData: C++ registers (J[B)Z, but Java declares no native method of "
            "that name",
            id="native-not-declared",
        ),
        pytest.param(
            _CPP,
            _JAVA.replace(
                "final int portId, final int length,", "final uint portId, final int length,"
            ),
            "read: C++ binds (III)[B, but Java declares public static <unknown Java type 'uint'>",
            id="unknown-java-type",
        ),
        pytest.param(
            _CPP,
            _JAVA.replace(
                "{\n", "{\n    private static native @Keep void nativeDevicesChanged();\n", 1
            ),
            "Java declares 3 native methods, of which this test can read 2",
            id="unreadable-native",
        ),
    ],
)
def test_reports_each_disagreement(cpp: str, java: str, problem: str) -> None:
    assert binding_problems(cpp, java) == [problem]


def test_reports_methods_it_cannot_find_in_cpp() -> None:
    java = "public final class QGCUsbSerialManager {}"
    assert binding_problems("void setNativeMethods() {}", java) == [
        "C++ declares no Java method with its JNI types",
        "C++ registers no native method",
    ]
    # A function that no macro gives a Java name is registered under its own, as by Qt.
    unnamed_native = _CPP.replace(
        "Q_DECLARE_JNI_NATIVE_METHOD_IN_CURRENT_SCOPE(jniDeviceNewData, nativeDeviceNewData)",
        "Q_DECLARE_JNI_NATIVE_METHOD_IN_CURRENT_SCOPE(jniDeviceNewData)",
    )
    assert binding_problems(unnamed_native, _JAVA) == [
        "jniDeviceNewData: C++ registers (J[B)Z, but Java declares no native method of that name",
        "nativeDeviceNewData: Java declares native (J[B)Z, but C++ does not register it, so its "
        "first call throws UnsatisfiedLinkError",
    ]
    unnamed = _CPP + 'static constexpr const char* kOpenSignature = "(Ljava/lang/String;J)I";\n'
    assert binding_problems(unnamed, _JAVA) == [
        'C++ has the JNI signature "(Ljava/lang/String;J)I" without a method name before it, '
        "so nothing checks it"
    ]


_JAVA_CLASS_HEAD = textwrap.dedent("""\
    package org.mavlink.qgroundcontrol.serial;

    import android.content.Context;
    import com.hoho.android.usbserial.driver.UsbSerialPort;
    import java.util.List;
    import java.util.Map;

    public final class QGCUsbSerialManager {
        interface NativeCallbacks {}
    """)


@pytest.mark.parametrize(
    ("declaration", "signature"),
    [
        ("static native void f();", "()V"),
        ("public static boolean f(final int a, final long b, boolean c)", "(IJZ)Z"),
        ("public static String[] f(final byte[] a, int[] b)", "([B[I)[Ljava/lang/String;"),
        ("static int[][] f(String... a)", "([Ljava/lang/String;)[[I"),
        (
            "static <T> List<T> f(Map<String, List<T>> a, java.nio.ByteBuffer b)",
            "(Ljava/util/Map;Ljava/nio/ByteBuffer;)Ljava/util/List;",
        ),
        (
            "public static synchronized Context f(@NonNull final Context a)",
            "(Landroid/content/Context;)Landroid/content/Context;",
        ),
        # A class of the source's own package needs no import.
        ("public static QGCUsbSerialResult[] f(final long a)", f"(J)[{_SERIAL}QGCUsbSerialResult;"),
        (
            "static void f(NativeCallbacks a, QGCUsbSerialDevices.UsbHost b)",
            f"({_SERIAL}QGCUsbSerialManager$NativeCallbacks;{_SERIAL}QGCUsbSerialDevices$UsbHost;)V",
        ),
        (
            "static UsbSerialPort.ControlLine f()",
            "()Lcom/hoho/android/usbserial/driver/UsbSerialPort$ControlLine;",
        ),
        ("static native void f(unsigned a);", "<unknown Java type 'unsigned'>"),
    ],
)
def test_derives_jni_signatures_from_java_declarations(declaration: str, signature: str) -> None:
    (method,) = java_methods(_JAVA_CLASS_HEAD + declaration)
    assert (method.name, method.signature) == ("f", signature)


@pytest.mark.parametrize(
    ("declaration", "signature"),
    [
        ("static void f(JNIEnv* env, jclass javaClass);", "()V"),
        ("static void f(JNIEnv*, jclass, jlong a, jbyteArray b, jint c)\n{\n}", "(J[BI)V"),
        (
            "static jboolean f(JNIEnv *env, jobject thiz, const jstring a,\n    jintArray b);",
            "(Ljava/lang/String;[I)Z",
        ),
        ("static void f(JNIEnv* env, jclass, QString a);", "<unknown C++ type 'QString'>"),
        ("static QString f(JNIEnv* env, jclass);", "<unknown C++ type 'QString'>"),
        ("static void f(jlong a);", "<no C++ function f(JNIEnv*, jclass, ...)>"),
    ],
)
def test_derives_jni_signatures_from_cpp_native_functions(declaration: str, signature: str) -> None:
    registration = (
        "\nconst JNINativeMethod methods[]{Q_JNI_NATIVE_SCOPED_METHOD(f, AndroidSerial)};"
    )
    assert cpp_natives(declaration + registration) == [("f", signature)]


@pytest.mark.parametrize(
    ("declaration", "signature"),
    [
        ('JavaMethod<void> f{"f"};', "()V"),
        ('JavaMethod<jint, jlong> f{"f"};', "(J)I"),
        (
            'JavaMethod<jbyteArray, jlong, jintArray,\n           jboolean, jstring>\n    f{"f"};',
            "(J[IZLjava/lang/String;)[B",
        ),
        (
            'JavaMethod<QtJniTypes::Info[], QtJniTypes::Info, jint[]> f{"f"};',
            f"({_SERIAL}Info;[I)[{_SERIAL}Info;",
        ),
        ('JavaMethod<jobjectArray, jobject> f{"f"};', "(Ljava/lang/Object;)[Ljava/lang/Object;"),
        # Qt takes neither: a jlong is no qint64 on a 64-bit ABI, and the class is not declared.
        ('JavaMethod<jint, qint64> f{"f"};', "<unknown C++ type 'qint64'>"),
        ('JavaMethod<QtJniTypes::Other[]> f{"f"};', "<unknown C++ type 'QtJniTypes::Other'>"),
        ('JavaMethod<Info> f{"f"};', "<unknown C++ type 'Info'>"),
    ],
)
def test_derives_jni_signatures_from_cpp_method_declarations(
    declaration: str, signature: str
) -> None:
    jni_class = 'Q_DECLARE_JNI_CLASS(Info, "org/mavlink/qgroundcontrol/serial/Info")\n'
    assert cpp_declarations(jni_class + declaration, CPP_METHOD) == [("f", "f", signature)]


_CPP_FIELDS = textwrap.dedent("""\
    template <typename T>
    struct JavaField : JavaBinding<jfieldID>
    {
        static constexpr auto kSignature = QtJniTypes::fieldSignature<T>();
    };

    struct JniPortInfoFields
    {
        JavaField<jstring> name{"name"};
        // JavaField<jint> removed{"removed"};
        JavaField<jstring>
            manufacturerName{"manufacturerName"};
        JavaField<jint> vendorId{"vendorId"};
    };

    static quint16 usbIdField(JNIEnv* env, jobject object, const JavaField<jint>& field);
    """)
_JAVA_FIELDS = textwrap.dedent("""\
    package org.mavlink.qgroundcontrol.serial;

    public final class QGCUsbSerialPortInfo {
        /** C++ reads it, unlike {@code public final int stale;}. */
        public final String name;
        public final String manufacturerName;
        public final int vendorId;
        public final int[] unread;

        QGCUsbSerialPortInfo(final String name) {}
    }
    """)


def test_agreeing_sources_have_no_field_problems() -> None:
    assert cpp_declarations(_CPP_FIELDS, CPP_FIELD) == [
        ("name", "name", "Ljava/lang/String;"),
        ("manufacturerName", "manufacturerName", "Ljava/lang/String;"),
        ("vendorId", "vendorId", "I"),
    ]
    assert field_problems(_CPP_FIELDS, _JAVA_FIELDS) == []


@pytest.mark.parametrize(
    ("cpp", "java", "problem"),
    [
        pytest.param(
            _CPP_FIELDS,
            _JAVA_FIELDS.replace("String name;", "String portName;"),
            "name: C++ reads Ljava/lang/String;, but Java declares no public final field of that "
            "name",
            id="missing-java-field",
        ),
        pytest.param(
            _CPP_FIELDS,
            _JAVA_FIELDS.replace("public final int vendorId;", "public final long vendorId;"),
            "vendorId: C++ reads I, but Java declares public final J",
            id="mismatched-type",
        ),
        pytest.param(
            _CPP_FIELDS,
            _JAVA_FIELDS.replace(
                "public final int vendorId;", "public static final int vendorId = 0;"
            ),
            "vendorId: C++ reads I, but Java declares no public final field of that name",
            id="static-java-field",
        ),
        pytest.param(
            _CPP_FIELDS,
            _JAVA_FIELDS.replace("public final int vendorId;", "public final uint vendorId;"),
            "vendorId: C++ reads I, but Java declares public final <unknown Java type 'uint'>",
            id="unknown-java-type",
        ),
        pytest.param(
            _CPP_FIELDS.replace("JavaField<jint> vendorId", "JavaField<jlong> vendorId"),
            _JAVA_FIELDS,
            "vendorId: C++ reads J, but Java declares public final I",
            id="mismatched-cpp-type",
        ),
        pytest.param(
            _CPP_FIELDS.replace("JavaField<jint> vendorId", "JavaField<quint16> vendorId"),
            _JAVA_FIELDS,
            "vendorId: C++ reads <unknown C++ type 'quint16'>, but Java declares public final I",
            id="unknown-cpp-type",
        ),
        pytest.param(
            _CPP_FIELDS.replace('name{"name"}', 'stableName{"name"}'),
            _JAVA_FIELDS,
            "stableName: C++ declares it for the Java field name, so what uses stableName gets "
            "name",
            id="declaration-named-for-another-field",
        ),
        pytest.param(
            _CPP_FIELDS + 'env->GetFieldID(portInfoClass, "vendorId", "I");\n',
            _JAVA_FIELDS,
            "vendorId: C++ reads the JNI type I written by hand, so nothing checks it against the "
            "type its value is read as",
            id="handwritten-field-type",
        ),
        pytest.param(
            "static void cachePortInfoFieldIds(QJniEnvironment& env) {}",
            _JAVA_FIELDS,
            "C++ declares no Java field with its JNI type",
            id="no-cpp-fields",
        ),
    ],
)
def test_reports_each_field_disagreement(cpp: str, java: str, problem: str) -> None:
    assert field_problems(cpp, java) == [problem]


_CPP_RESULTS = textwrap.dedent("""\
    namespace AndroidSerial {
    enum class FlowControl
    {
        None = 0,
        RtsCts
    };

    /// How an operation on a port went.
    enum class Result : int
    {
        Ok = 0,
        Failed = -1,    ///< The call could not be made.
        IoError = -2,   ///< The device did not carry it out.
        // Removed = -3,
        NotOpen = -4    ///< No port is open under this handle.
    };

    enum class ResourceErrorReason : int
    {
        DeviceDetached = 1,
        ReadFailed = 2,
    };
    }  // namespace AndroidSerial
    """)
_JAVA_RESULTS = textwrap.dedent("""\
    package org.mavlink.qgroundcontrol.serial;

    final class QGCUsbSerialResult {
        static final int OK = 0;
        /** It failed for a reason not listed here, unlike {@code static final int STALE = -5;}. */
        static final int FAILED = -1;
        static final int IO_ERROR = -2;
        static final int NOT_OPEN = -4;

        private QGCUsbSerialResult() {}
    }
    """)
_JAVA_REASONS = textwrap.dedent("""\
    package org.mavlink.qgroundcontrol.serial;

    final class QGCUsbSerialResourceError {
        @Retention(RetentionPolicy.SOURCE)
        @IntDef({DEVICE_DETACHED, READ_FAILED})
        @interface Reason {}

        static final int DEVICE_DETACHED = 1;
        static final int READ_FAILED = 2;

        private QGCUsbSerialResourceError() {}
    }
    """)


def test_agreeing_sources_have_no_result_code_problems() -> None:
    assert cpp_enumerators(_CPP_RESULTS, "Result") == {
        "Ok": 0,
        "Failed": -1,
        "IoError": -2,
        "NotOpen": -4,
    }
    assert java_int_constants(_JAVA_RESULTS) == {
        "OK": 0,
        "FAILED": -1,
        "IO_ERROR": -2,
        "NOT_OPEN": -4,
    }
    assert shared_value_problems(_CPP_RESULTS, "Result", _JAVA_RESULTS) == []


def test_compares_each_enum_class_with_its_own_java_constants() -> None:
    assert cpp_enumerators(_CPP_RESULTS, "ResourceErrorReason") == {
        "DeviceDetached": 1,
        "ReadFailed": 2,
    }
    assert java_int_constants(_JAVA_REASONS) == {"DEVICE_DETACHED": 1, "READ_FAILED": 2}
    assert shared_value_problems(_CPP_RESULTS, "ResourceErrorReason", _JAVA_REASONS) == []
    assert shared_value_problems(
        _CPP_RESULTS, "ResourceErrorReason", _JAVA_REASONS.replace("FAILED = 2", "FAILED = 3")
    ) == ["ReadFailed: C++ has 2, but Java has READ_FAILED = 3"]


@pytest.mark.parametrize(
    ("cpp", "java", "problem"),
    [
        pytest.param(
            _CPP_RESULTS,
            _JAVA_RESULTS.replace("IO_ERROR = -2", "IO_ERROR = -3"),
            "IoError: C++ has -2, but Java has IO_ERROR = -3",
            id="mismatched-value",
        ),
        pytest.param(
            _CPP_RESULTS,
            _JAVA_RESULTS.replace("    static final int NOT_OPEN = -4;\n", ""),
            "NotOpen: C++ has -4, but Java declares no constant of that name",
            id="missing-java-constant",
        ),
        pytest.param(
            _CPP_RESULTS.replace("    IoError = -2,", ""),
            _JAVA_RESULTS,
            "IO_ERROR: Java has -2, but C++ declares no IoError",
            id="missing-cpp-enumerator",
        ),
        pytest.param(
            # C++ gives it the value after that of Failed.
            _CPP_RESULTS.replace("IoError = -2,", "IoError,"),
            _JAVA_RESULTS,
            "IoError: C++ has 0, but Java has IO_ERROR = -2",
            id="implicit-cpp-value",
        ),
        pytest.param(
            _CPP_RESULTS.replace("IoError = -2,", "IoError = Failed - 1,"),
            _JAVA_RESULTS,
            "IoError: this test cannot read its value in C++",
            id="unreadable-cpp-value",
        ),
        pytest.param(
            _CPP_RESULTS,
            _JAVA_RESULTS.replace("IO_ERROR = -2", "IO_ERROR = FAILED - 1"),
            "IO_ERROR: this test cannot read its value in Java",
            id="unreadable-java-value",
        ),
        pytest.param(
            _CPP_RESULTS.replace("enum class Result", "enum class Outcome"),
            _JAVA_RESULTS,
            "C++ declares no enumerator of enum class Result",
            id="no-cpp-enumerators",
        ),
        pytest.param(
            _CPP_RESULTS,
            _JAVA_RESULTS.replace("static final int", "static final long"),
            "Java declares no int constant",
            id="no-java-constants",
        ),
    ],
)
def test_reports_each_result_code_disagreement(cpp: str, java: str, problem: str) -> None:
    assert shared_value_problems(cpp, "Result", java) == [problem]


_CPP_RESULT_RANGE = textwrap.dedent("""\
    template <typename... Args>
    static Result callJavaCommand(const JavaMethod<jint, Args...>& method, Args... args)
    {
        const jint result = callJava(env, method, static_cast<jint>(Result::Failed), args...);
        if (result > static_cast<jint>(Result::Ok) || result < static_cast<jint>(Result::NotOpen)) {
            // Not result < static_cast<jint>(Result::IoError), which would take NotOpen for no result.
            return Result::Failed;
        }

        return static_cast<Result>(result);
    }
    """)


def test_range_of_every_result_code_has_no_problems() -> None:
    assert result_range_problems(_CPP_RESULT_RANGE, _CPP_RESULTS) == []


@pytest.mark.parametrize(
    ("cpp", "problem"),
    [
        pytest.param(
            _CPP_RESULT_RANGE.replace("(Result::NotOpen))", "(Result::IoError))"),
            "NotOpen: C++ takes -4 from Java for no result, only -2 to 0",
            id="result-below-the-range",
        ),
        pytest.param(
            _CPP_RESULT_RANGE.replace("result <", "code <"),
            "C++ checks what Java returns against no range of results this test can read",
            id="no-range",
        ),
    ],
)
def test_reports_each_result_range_problem(cpp: str, problem: str) -> None:
    assert result_range_problems(cpp, _CPP_RESULTS) == [problem]


_CPP_READ = textwrap.dedent("""\
    static void jniDeviceNewData(JNIEnv* env, jobject, jlong token, jbyteArray data)
    {
        // constexpr jsize kMaxNativePayloadBytes = 1024;
        constexpr jsize kMaxNativePayloadBytes = 16 * 1024;

        const jsize len = env->GetArrayLength(data);
        const jsize cappedLen = (len > kMaxNativePayloadBytes) ? kMaxNativePayloadBytes : len;
    }
    """)
_JAVA_READ = textwrap.dedent("""\
    final class QGCUsbSerialReader {
        // Not READ_BUF_SIZE = 32768, which exceeds kMaxNativePayloadBytes in AndroidSerialJni.cc.
        private static final int READ_BUF_SIZE = 2048;

        void start() {
            driverPort.setReadQueue(2, READ_BUF_SIZE);
        }
    }
    """)


def test_read_buffer_up_to_the_native_payload_has_no_problems() -> None:
    assert read_buffer_problems(_CPP_READ, _JAVA_READ) == []
    assert read_buffer_problems(_CPP_READ, _JAVA_READ.replace("= 2048", "= 16384")) == []


@pytest.mark.parametrize(
    ("cpp", "java", "problem"),
    [
        pytest.param(
            _CPP_READ,
            _JAVA_READ.replace("= 2048", "= 16385"),
            "Java passes reads of up to READ_BUF_SIZE = 16385 bytes to C++, which truncates them "
            "to kMaxNativePayloadBytes = 16384",
            id="buffer-over-payload",
        ),
        pytest.param(
            _CPP_READ.replace("kMaxNativePayloadBytes", "kMaxPayloadBytes"),
            _JAVA_READ,
            "C++ declares no kMaxNativePayloadBytes with a value this test can read",
            id="missing-cpp-constant",
        ),
        pytest.param(
            _CPP_READ,
            _JAVA_READ.replace("= 2048", "= 2 * KIBIBYTE"),
            "Java declares no READ_BUF_SIZE with a value this test can read",
            id="unreadable-java-value",
        ),
    ],
)
def test_reports_each_read_buffer_problem(cpp: str, java: str, problem: str) -> None:
    assert read_buffer_problems(cpp, java) == [problem]


_CPP_FLOW_CONTROL = textwrap.dedent("""\
    /// The flow control a USB serial driver may have.
    enum class FlowControl
    {
        None = 0,
        RtsCts,
        // DtrDsr,
        XonXoff,
    };
    """)
_JAVA_CODES = textwrap.dedent("""\
    public final class QGCUsbSerialManager {
        // Not `case NONE -> 1;`, which C++ takes for RTS_CTS.
        private static int flowControlCode(final UsbSerialPort.FlowControl flowControl) {
            return switch (flowControl) {
                case NONE -> 0;
                case RTS_CTS -> 1;
                case XON_XOFF -> 2;
            };
        }

        private static int controlLineCode(final UsbSerialPort.ControlLine controlLine) {
            return switch (controlLine) {
                case RTS -> 0;
                case CTS -> 1;
                case DTR -> 2;
            };
        }

        public static int setFlowControl(final long handle, final int flowControl) {
            for (final UsbSerialPort.FlowControl target : UsbSerialPort.FlowControl.values()) {
                if (flowControlCode(target) == flowControl) {
                    return command(handle, "set flow control", port -> port.setFlowControl(target));
                }
            }
            return QGCUsbSerialResult.UNSUPPORTED;
        }

        public static int[] getControlLines(final long handle) {
            return query(handle, "get control lines", new int[0],
                    port -> port.controlLines().stream().mapToInt(
                            QGCUsbSerialManager::controlLineCode).toArray());
        }
    }
    """)


def test_agreeing_sources_have_no_flow_control_problems() -> None:
    assert cpp_enumerators(_CPP_FLOW_CONTROL, "FlowControl") == {
        "None": 0,
        "RtsCts": 1,
        "XonXoff": 2,
    }
    assert cpp_enumerators("enum Parity { NoParity, EvenParity = 2, OddParity };", "Parity") == {
        "NoParity": 0,
        "EvenParity": 2,
        "OddParity": 3,
    }
    assert java_switch_codes(_JAVA_CODES, "flowControlCode") == {
        "NONE": 0,
        "RTS_CTS": 1,
        "XON_XOFF": 2,
    }
    assert flow_control_problems(_CPP_FLOW_CONTROL, _JAVA_CODES) == []


@pytest.mark.parametrize(
    ("cpp", "java", "problems"),
    [
        pytest.param(
            # C++ numbers the enumerators after it one higher.
            _CPP_FLOW_CONTROL.replace("// DtrDsr,", "DtrDsr,"),
            _JAVA_CODES,
            [
                "DtrDsr: C++ has 2, but Java declares no constant of that name",
                "XonXoff: C++ has 3, but Java has XON_XOFF = 2",
            ],
            id="cpp-enumerator-before-others",
        ),
        pytest.param(
            _CPP_FLOW_CONTROL,
            _JAVA_CODES.replace("case RTS_CTS -> 1;", "case RTS_CTS -> 4;"),
            ["RtsCts: C++ has 1, but Java has RTS_CTS = 4"],
            id="mismatched-java-code",
        ),
        pytest.param(
            _CPP_FLOW_CONTROL,
            _JAVA_CODES.replace("case RTS_CTS -> 1;", "case RTS_CTS -> flowControl.ordinal();"),
            ["RTS_CTS: this test cannot read its value in Java"],
            id="unreadable-java-code",
        ),
        pytest.param(
            _CPP_FLOW_CONTROL,
            _JAVA_CODES.replace("case XON_XOFF -> 2;", "default -> 2;"),
            ["Java declares no flowControlCode() with a switch this test can read"],
            id="unreadable-java-case",
        ),
        pytest.param(
            _CPP_FLOW_CONTROL,
            _JAVA_CODES.replace("int flowControlCode(", "int flowControlNumber("),
            ["Java declares no flowControlCode() with a switch this test can read"],
            id="no-java-switch",
        ),
        pytest.param(
            _CPP_FLOW_CONTROL.replace("enum class FlowControl", "enum class Flow"),
            _JAVA_CODES,
            ["C++ declares no enumerator of enum class FlowControl"],
            id="no-cpp-enumerators",
        ),
    ],
)
def test_reports_each_flow_control_problem(cpp: str, java: str, problems: list[str]) -> None:
    assert flow_control_problems(cpp, java) == problems


_CPP_CONTROL_LINES = textwrap.dedent("""\
    static QSerialPort::PinoutSignals callJavaControlLines(PortHandle handle)
    {
        // Not kSignals[] = {QSerialPort::ClearToSendSignal}, which Java numbers 1.
        static constexpr QSerialPort::PinoutSignal kSignals[] = {
            QSerialPort::RequestToSendSignal, QSerialPort::ClearToSendSignal,
            QSerialPort::DataTerminalReadySignal,
        };

        QSerialPort::PinoutSignals data = QSerialPort::PinoutSignals();
        for (const int line : callJavaIntArray(handle)) {
            if (line < 0 || line >= static_cast<int>(std::size(kSignals))) {
                continue;
            }
            data |= kSignals[line];
        }

        return data;
    }
    """)


def test_agreeing_sources_have_no_control_line_problems() -> None:
    assert cpp_array(_CPP_CONTROL_LINES, "kSignals") == [
        "RequestToSendSignal",
        "ClearToSendSignal",
        "DataTerminalReadySignal",
    ]
    assert java_switch_codes(_JAVA_CODES, "controlLineCode") == {"RTS": 0, "CTS": 1, "DTR": 2}
    assert control_line_problems(_CPP_CONTROL_LINES, _JAVA_CODES) == []


@pytest.mark.parametrize(
    ("cpp", "java", "problems"),
    [
        pytest.param(
            _CPP_CONTROL_LINES.replace(
                "QSerialPort::RequestToSendSignal, QSerialPort::ClearToSendSignal,",
                "QSerialPort::ClearToSendSignal, QSerialPort::RequestToSendSignal,",
            ),
            _JAVA_CODES,
            [
                "ClearToSendSignal: C++ has 0, but Java has CTS = 1",
                "RequestToSendSignal: C++ has 1, but Java has RTS = 0",
            ],
            id="cpp-order",
        ),
        pytest.param(
            _CPP_CONTROL_LINES,
            _JAVA_CODES.replace("case DTR -> 2;", "case DTR -> 3;"),
            ["DataTerminalReadySignal: C++ has 2, but Java has DTR = 3"],
            id="mismatched-java-code",
        ),
        pytest.param(
            _CPP_CONTROL_LINES.replace("        QSerialPort::DataTerminalReadySignal,\n", ""),
            _JAVA_CODES,
            ["DTR: Java has 2, but C++ declares no DataTerminalReadySignal"],
            id="missing-cpp-signal",
        ),
        pytest.param(
            _CPP_CONTROL_LINES,
            _JAVA_CODES.replace("case DTR -> 2;", "case BREAK -> 2;"),
            [
                "DataTerminalReadySignal: C++ has 2, but Java declares no DTR",
                "BREAK: Java has 2, but C++ declares no name for it",
            ],
            id="line-without-a-signal",
        ),
        pytest.param(
            _CPP_CONTROL_LINES.replace("kSignals[] = {\n", "kSignals[3] = {\n"),
            _JAVA_CODES,
            ["C++ declares no kSignals with elements this test can read"],
            id="no-cpp-array",
        ),
    ],
)
def test_reports_each_control_line_problem(cpp: str, java: str, problems: list[str]) -> None:
    assert control_line_problems(cpp, java) == problems


_CPP_PORT_INFO = textwrap.dedent("""\
    namespace {
    // Not kStableUsbNamePrefix("serial:"), which no name that Java builds starts with.
    constexpr QLatin1String kStableUsbNamePrefix("usb:");
    }  // namespace

    bool QSerialPortInfo::isUsbLocation(const QString& systemLocation)
    {
        return systemLocation.startsWith(QLatin1String("/dev/bus/usb/")) ||
               systemLocation.startsWith(kStableUsbNamePrefix);
    }
    """)
_JAVA_PORT_NAME = textwrap.dedent("""\
    record QGCUsbSerialPortName(String deviceName, int portIndex) {
        private static final String PORT_SUFFIX = "#p";
        private static final String STABLE_NAME_PREFIX = "usb:";

        static String stableDeviceName(final UsbDevice device, final String serialNumber) {
            return String.format(Locale.ROOT, "%s%04x:%04x:%s", STABLE_NAME_PREFIX,
                    device.getVendorId(), device.getProductId(), serialNumber);
        }

        boolean isStable() {
            return deviceName.startsWith(STABLE_NAME_PREFIX);
        }
    }
    """)


def test_agreeing_sources_have_no_stable_name_prefix_problems() -> None:
    assert string_constant(_CPP_PORT_INFO, "kStableUsbNamePrefix") == "usb:"
    assert string_constant(_JAVA_PORT_NAME, "STABLE_NAME_PREFIX") == "usb:"
    assert stable_name_prefix_problems(_CPP_PORT_INFO, _JAVA_PORT_NAME) == []


@pytest.mark.parametrize(
    ("cpp", "java", "problem"),
    [
        pytest.param(
            _CPP_PORT_INFO,
            _JAVA_PORT_NAME.replace('STABLE_NAME_PREFIX = "usb:"', 'STABLE_NAME_PREFIX = "USB:"'),
            'Java starts a stable port name with STABLE_NAME_PREFIX = "USB:", but C++ takes a name '
            'for one that starts with kStableUsbNamePrefix = "usb:"',
            id="mismatched-prefix",
        ),
        pytest.param(
            _CPP_PORT_INFO.replace('kStableUsbNamePrefix("usb:")', 'kStablePrefix("usb:")'),
            _JAVA_PORT_NAME,
            "C++ declares no kStableUsbNamePrefix with a text this test can read",
            id="missing-cpp-constant",
        ),
        pytest.param(
            _CPP_PORT_INFO,
            _JAVA_PORT_NAME.replace(
                'STABLE_NAME_PREFIX = "usb:"', 'STABLE_NAME_PREFIX = "usb" + SEP'
            ),
            "Java declares no STABLE_NAME_PREFIX with a text this test can read",
            id="unreadable-java-text",
        ),
    ],
)
def test_reports_each_stable_name_prefix_problem(cpp: str, java: str, problem: str) -> None:
    assert stable_name_prefix_problems(cpp, java) == [problem]


_CPP_PARAMETERS = textwrap.dedent("""\
    static std::optional<jint> toJavaDataBits(QSerialPort::DataBits dataBits)
    {
        switch (dataBits) {
            case QSerialPort::Data7:
            case QSerialPort::Data8:
                return static_cast<jint>(dataBits);
        }

        return std::nullopt;
    }

    static std::optional<jint> toJavaStopBits(QSerialPort::StopBits stopBits)
    {
        switch (stopBits) {
            case QSerialPort::OneStop:
                return 1;
            // case QSerialPort::OneAndHalfStop: return 3;
            case QSerialPort::TwoStop:
                return 2;
        }

        return std::nullopt;
    }

    static std::optional<jint> toJavaParity(QSerialPort::Parity parity)
    {
        switch (parity) {
            case QSerialPort::NoParity:
                return 0;
            case QSerialPort::OddParity:
                return 1;
        }

        return std::nullopt;
    }

    Result setParameters(QSerialPort::DataBits dataBits, QSerialPort::Parity parity)
    {
        const std::optional<jint> javaDataBits = toJavaDataBits(dataBits);
        const std::optional<jint> javaParity = toJavaParity(parity);
    }
    """)
# QSerialPort numbers odd parity 3, which is not what C++ sends for it.
_CPP_PORT = textwrap.dedent("""\
    class QSerialPort : public QIODevice
    {
    public:
        enum DataBits
        {
            Data7 = 7,
            Data8 = 8
        };
        Q_ENUM(DataBits)

        enum Parity
        {
            NoParity = 0,
            OddParity = 3
        };
        Q_ENUM(Parity)
    };
    """)
_JAVA_LIBRARY_TEST = textwrap.dedent("""\
    public class QGCUsbSerialLibraryContractTest {
        @Test
        public void dataBitsStopBitsAndParity_haveTheNumbersThatCppSends() {
            assertEquals(7, UsbSerialPort.DATABITS_7);
            assertEquals(8, UsbSerialPort.DATABITS_8);
            assertEquals(1, UsbSerialPort.STOPBITS_1);
            // assertEquals(3, UsbSerialPort.STOPBITS_1_5);
            assertEquals(2, UsbSerialPort.STOPBITS_2);
            assertEquals(0, UsbSerialPort.PARITY_NONE);
            assertEquals(1, UsbSerialPort.PARITY_ODD);
            assertEquals(UsbSerialPort.FlowControl.NONE, port.getFlowControl());
        }
    }
    """)


def test_agreeing_sources_have_no_serial_parameter_problems() -> None:
    assert cpp_switch_values(_CPP_PARAMETERS, "toJavaDataBits", _CPP_PORT) == {
        "Data7": 7,
        "Data8": 8,
    }
    assert cpp_switch_values(_CPP_PARAMETERS, "toJavaStopBits", _CPP_PORT) == {
        "OneStop": 1,
        "TwoStop": 2,
    }
    assert cpp_switch_values(_CPP_PARAMETERS, "toJavaParity", _CPP_PORT) == {
        "NoParity": 0,
        "OddParity": 1,
    }
    assert java_library_constants(_JAVA_LIBRARY_TEST) == {
        "DATABITS_7": 7,
        "DATABITS_8": 8,
        "STOPBITS_1": 1,
        "STOPBITS_2": 2,
        "PARITY_NONE": 0,
        "PARITY_ODD": 1,
    }
    assert serial_parameter_problems(_CPP_PARAMETERS, _CPP_PORT, _JAVA_LIBRARY_TEST) == []


@pytest.mark.parametrize(
    ("cpp", "port", "java", "problem"),
    [
        pytest.param(
            _CPP_PARAMETERS.replace("return 2;", "return 3;"),
            _CPP_PORT,
            _JAVA_LIBRARY_TEST,
            "TwoStop: C++ has 3, but Java has STOPBITS_2 = 2",
            id="mismatched-cpp-number",
        ),
        pytest.param(
            _CPP_PARAMETERS,
            _CPP_PORT.replace("Data7 = 7,", "Data7 = 9,"),
            _JAVA_LIBRARY_TEST,
            "Data7: C++ has 9, but Java has DATABITS_7 = 7",
            id="mismatched-enumerator-that-cpp-sends-as-it-is",
        ),
        pytest.param(
            _CPP_PARAMETERS,
            _CPP_PORT,
            _JAVA_LIBRARY_TEST.replace(
                "(1, UsbSerialPort.PARITY_ODD)", "(3, UsbSerialPort.PARITY_ODD)"
            ),
            "OddParity: C++ has 1, but Java has PARITY_ODD = 3",
            id="mismatched-java-number",
        ),
        pytest.param(
            _CPP_PARAMETERS,
            _CPP_PORT,
            _JAVA_LIBRARY_TEST.replace("        assertEquals(2, UsbSerialPort.STOPBITS_2);\n", ""),
            "TwoStop: C++ has 2, but Java declares no STOPBITS_2",
            id="missing-java-constant",
        ),
        pytest.param(
            _CPP_PARAMETERS.replace("return 2;", "return kTwoStopBits;"),
            _CPP_PORT,
            _JAVA_LIBRARY_TEST,
            "TwoStop: this test cannot read its value in C++",
            id="unreadable-cpp-number",
        ),
        pytest.param(
            _CPP_PARAMETERS,
            _CPP_PORT.replace("Data7 = 7,\n        Data8 = 8\n", "Data7 = 7\n"),
            _JAVA_LIBRARY_TEST,
            "Data8: this test cannot read its value in C++",
            id="no-enumerator-for-what-cpp-sends-as-it-is",
        ),
        pytest.param(
            _CPP_PARAMETERS.replace("case QSerialPort::TwoStop:", "default:"),
            _CPP_PORT,
            _JAVA_LIBRARY_TEST,
            "C++ declares no toJavaStopBits() with a switch this test can read",
            id="unreadable-cpp-label",
        ),
        pytest.param(
            _CPP_PARAMETERS.replace(
                "toJavaParity(QSerialPort::Parity parity)", "toParity(int parity)"
            ),
            _CPP_PORT,
            _JAVA_LIBRARY_TEST,
            "C++ declares no toJavaParity() with a switch this test can read",
            id="no-cpp-switch",
        ),
        pytest.param(
            _CPP_PARAMETERS,
            _CPP_PORT,
            _JAVA_LIBRARY_TEST.replace("UsbSerialPort.", "CdcAcmSerialPort."),
            "Java states no number of UsbSerialPort for data bits, stop bits or parity",
            id="no-java-constants",
        ),
    ],
)
def test_reports_each_serial_parameter_problem(
    cpp: str, port: str, java: str, problem: str
) -> None:
    assert serial_parameter_problems(cpp, port, java) == [problem]
