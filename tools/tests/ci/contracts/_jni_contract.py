"""Readers of the C++ and Java sources for test_android_serial_jni_contract.py.

Each `*_problems` function describes every disagreement between the sources it is given, including
declarations it cannot read, so that the contract cannot pass by comparing nothing.
"""

from __future__ import annotations

import math
import re
from dataclasses import dataclass
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from collections.abc import Iterable, Mapping

_LITERAL_OR_COMMENT = re.compile(r'"(?:\\.|[^"\\\n])*"|/\*.*?\*/|//[^\n]*', re.DOTALL)
# C++ declares a Java method it calls with the JNI types of what the method returns and of what it
# takes, as in `JavaMethod<jint, jstring, jlong> open{"open"};`, and a Java field it reads with
# the field's JNI type, as in `JavaField<jint> vendorId{"vendorId"};`. Qt derives the JNI signature
# from those types (QtJniTypes::methodSignature), and a call compiles only with arguments of them.
_CPP_DECLARATION = (
    r"\b{template}\s*<(?P<types>[^<>;{{}}()]*)>\s*(?P<handle>\w+)\s*"
    r'\{{\s*"(?P<name>\w+)"\s*\}}'
)
CPP_METHOD = re.compile(_CPP_DECLARATION.format(template="JavaMethod"))
CPP_FIELD = re.compile(_CPP_DECLARATION.format(template="JavaField"))
# The Java class behind a C++ type of such a declaration: QtJniTypes::QGCUsbSerialPortInfo is the
# class that Q_DECLARE_JNI_CLASS(QGCUsbSerialPortInfo, "org/.../QGCUsbSerialPortInfo") names.
_CPP_JNI_CLASS = re.compile(
    r'\bQ_DECLARE_JNI_CLASS\s*\(\s*(?P<type>\w+)\s*,\s*"(?P<name>[\w/$]+)"\s*\)'
)
# A JNI signature that C++ writes by hand after the name of its method. A pair that opens a brace
# initializer is a JNINativeMethod, {"nativeDevicesChanged", "()V", function}; any other names a
# Java method C++ calls, as in GetStaticMethodID(javaClass, "open", "(Ljava/lang/String;J)I").
_CPP_HANDWRITTEN_METHOD = re.compile(
    r'(?P<native>\{\s*)?"(?P<name>\w+)"\s*,\s*"(?P<signature>\([^"]*)"'
)
_JNI_SIGNATURE_LITERAL = re.compile(r'"\([\w/$;\[]*\)[\w/$;\[]+"')
# C++ registers a function as a native method with Q_JNI_NATIVE_SCOPED_METHOD(function, Scope),
# under the Java name that Q_DECLARE_JNI_NATIVE_METHOD_IN_CURRENT_SCOPE(function, name) gives it.
_CPP_NATIVE_REGISTRATION = re.compile(r"\bQ_JNI_NATIVE_(?:SCOPED_)?METHOD\s*\(\s*(?P<function>\w+)")
_CPP_NATIVE_NAME = re.compile(
    r"\bQ_DECLARE_JNI_NATIVE_METHOD(?:_IN_CURRENT_SCOPE)?\s*\(\s*(?P<function>\w+)\s*"
    r"(?:,\s*(?P<name>\w+)\s*)?\)"
)
# Qt derives the JNI signature it registers such a function under from the types of the function
# itself, which is declared like `static void jniDevicesChanged(JNIEnv* env, jclass, jlong token)`:
# the parameters after the JNI environment and the Java class are those of the Java method.
_CPP_NATIVE_FUNCTION = re.compile(
    r"\b(?P<returns>\w+)\s+(?P<name>\w+)\s*\(\s*JNIEnv\s*\*\s*\w*\s*,\s*j(?:class|object)\b\s*\w*"
    r"\s*(?P<parameters>(?:,[^()]*)?)\)"
)
# A JNI type that C++ writes by hand after the name of its field, as in
# GetFieldID(javaClass, "vendorId", "I").
_CPP_HANDWRITTEN_FIELD = re.compile(
    r'"(?P<name>\w+)"\s*,\s*"(?P<type>\[*(?:[ZBCSIJFD]|L[\w/$]+;))"'
)

_JAVA_PACKAGE = re.compile(r"^\s*package\s+([\w.]+)\s*;", re.MULTILINE)
_JAVA_IMPORT = re.compile(r"^\s*import\s+([\w.]+)\.(\w+)\s*;", re.MULTILINE)
_JAVA_TYPE_DECLARATION = re.compile(r"\b(?:class|interface|enum)\s+(\w+)")
# java.lang, which Java imports implicitly; any other class a source names without declaring or
# importing it belongs to the source's own package.
_JAVA_LANG = ("CharSequence", "Class", "Integer", "Long", "Object", "String", "Throwable")
# Packages start lower case and classes upper case, so `a.b.Outer.Inner` splits without a lookup.
_JAVA_CLASS = re.compile(
    r"(?P<package>(?:[a-z_]\w*\.)*)(?P<outer>[A-Z]\w*)(?P<nested>(?:\.[A-Z]\w*)*)"
)
# Type arguments and parameters; the character set keeps a match inside one declaration.
_JAVA_GENERICS = re.compile(r"<[\w\s,.?&\[\]]*>")
_JAVA_METHOD = re.compile(
    r"(?P<modifiers>(?:\b(?:public|protected|private|abstract|static|final|synchronized|native"
    r"|strictfp|default)\s+)+)"
    r"(?P<returns>[\w.]+(?:\s*\[\s*\])*)\s+(?P<name>\w+)\s*\((?P<parameters>[^)]*)\)"
)
# A field C++ can read of any instance, declared like `public final int vendorId;`.
_JAVA_FIELD = re.compile(r"\bpublic\s+final\s+(?P<type>[\w.]+(?:\s*\[\s*\])*)\s+(?P<name>\w+)\s*;")
# A value Java shares with C++, declared like `static final int NOT_OPEN = -4;` with any modifiers.
_JAVA_INT_CONSTANT = re.compile(r"\bint\s+(?P<name>[A-Z][A-Z\d_]*)\s*=(?P<value>[^;]*);")
# Java numbers the constants of one of the library's enums in a method declared like
# `private static int flowControlCode(final UsbSerialPort.FlowControl flowControl)`, whose body is
# `return switch (flowControl) { case NONE -> 0; case RTS_CTS -> 1; };`.
_JAVA_SWITCH = (
    r"\b{method}\s*\([^()]*\)\s*\{{\s*return\s+switch\s*\([^()]*\)\s*\{{(?P<cases>[^{{}}]*)\}}"
)
_JAVA_SWITCH_CASE = re.compile(r"\bcase\s+(?P<name>\w+)\s*->(?P<value>[^;]*);")
# A Java unit test states the number of a constant of the library's UsbSerialPort for data bits,
# stop bits or parity as `assertEquals(3, UsbSerialPort.STOPBITS_1_5);`, and fails where the
# library has another.
_JAVA_LIBRARY_CONSTANT = re.compile(
    r"\bassertEquals\s*\((?P<value>[^,()]*),\s*UsbSerialPort\s*\.\s*"
    r"(?P<name>(?:DATABITS|STOPBITS|PARITY)_[A-Z\d_]+)\s*\)"
)
# The values C++ shares with Java are the enumerators of an enum, declared like
# `enum class Result : int { Ok = 0, NotOpen = -4 };`. This follows the name of the enum.
_CPP_ENUM_BODY = r"\b[^{;]*\{(?P<enumerators>[^}]*)\}"
# The value is empty where C++ numbers an enumerator implicitly.
_CPP_ENUMERATOR = re.compile(r"(?P<name>\w+)\s*(?:=(?P<value>[^,]*))?")
# C++ takes what a Java command returns for a result only from one enumerator to another, as in
# `result > static_cast<jint>(Result::Ok) || result < static_cast<jint>(Result::AlreadyOpen)`.
_CPP_RESULT_BOUND = re.compile(
    r"\bresult\s*(?P<side>[<>])\s*static_cast\s*<\s*jint\s*>\s*\(\s*Result::(?P<name>\w+)\s*\)"
)
# C++ takes the code of a control line for an index into an array declared like
# `static constexpr QSerialPort::PinoutSignal kSignals[] = {QSerialPort::RequestToSendSignal};`.
_CPP_ARRAY = r"\b{name}\s*\[\s*\]\s*=\s*\{{(?P<elements>[^{{}};]*)\}}"
# C++ turns a value of one of QSerialPort's enums into the number it sends to Java in a function
# declared like `static std::optional<jint> toJavaParity(QSerialPort::Parity parity)`, whose
# switch lists each value as `case QSerialPort::OddParity: return 1;`.
_CPP_SWITCH = (
    r"\b{function}\s*\(\s*QSerialPort::(?P<enum>\w+)\s+(?P<operand>\w+)\s*\)\s*\{{\s*"
    r"switch\s*\(\s*(?P=operand)\s*\)\s*\{{(?P<cases>[^{{}}]*)\}}"
)
# Labels may share what they return.
_CPP_SWITCH_CASE = re.compile(r"(?P<labels>(?:\bcase\s+[\w:]+\s*)+)return\b(?P<value>[^;]*);")
_CPP_CASE_LABEL = re.compile(r"\bcase\s+(?:\w+::)*(\w+)\s*:")
# A label that the reader of a switch cannot read keeps it from reading the switch at all.
_SWITCH_LABEL = re.compile(r"\b(?:case|default)\b")
_JNI_PRIMITIVES = {
    "void": "V",
    "boolean": "Z",
    "byte": "B",
    "char": "C",
    "short": "S",
    "int": "I",
    "long": "J",
    "float": "F",
    "double": "D",
}
# The JNI descriptor that Qt gives a C++ type (QtJniTypes::Traits).
_CPP_JNI_TYPES = {
    "void": "V",
    "jstring": "Ljava/lang/String;",
    "jobject": "Ljava/lang/Object;",
    "jobjectArray": "[Ljava/lang/Object;",
    **{f"j{java}": jni for java, jni in _JNI_PRIMITIVES.items() if java != "void"},
    **{f"j{java}Array": f"[{jni}" for java, jni in _JNI_PRIMITIVES.items() if java != "void"},
}
# The constant of the library's UsbSerialPort that means what a value of QSerialPort's enums does.
_LIBRARY_CONSTANTS = {
    "Data5": "DATABITS_5",
    "Data6": "DATABITS_6",
    "Data7": "DATABITS_7",
    "Data8": "DATABITS_8",
    "OneStop": "STOPBITS_1",
    "OneAndHalfStop": "STOPBITS_1_5",
    "TwoStop": "STOPBITS_2",
    "NoParity": "PARITY_NONE",
    "OddParity": "PARITY_ODD",
    "EvenParity": "PARITY_EVEN",
    "MarkParity": "PARITY_MARK",
    "SpaceParity": "PARITY_SPACE",
}
# The line of the library's UsbSerialPort.ControlLine that a signal of QSerialPort is.
_CONTROL_LINES = {
    "RequestToSendSignal": "RTS",
    "ClearToSendSignal": "CTS",
    "DataTerminalReadySignal": "DTR",
    "DataSetReadySignal": "DSR",
    "DataCarrierDetectSignal": "CD",
    "RingIndicatorSignal": "RI",
}


@dataclass(frozen=True)
class _JavaMethod:
    name: str
    signature: str
    modifiers: frozenset[str]


def _code(source: str, *, strings: bool) -> str:
    """The source without its comments and, unless *strings*, with its string literals emptied."""

    def replacement(match: re.Match[str]) -> str:
        if not match[0].startswith('"'):
            return " "
        return match[0] if strings else '""'

    return _LITERAL_OR_COMMENT.sub(replacement, source)


def _cpp_jni_type(cpp_type: str, classes: dict[str, str]) -> str:
    """JNI descriptor that Qt derives from a C++ type such as ``jlong`` or ``jbyteArray``.

    *classes* are the Java classes that the source names with Q_DECLARE_JNI_CLASS: a type of
    one, such as ``QtJniTypes::QGCUsbSerialPortInfo``, is an object of it, and ``[]`` after a
    type makes an array of it. Raises ValueError for a type that is no JNI type, so that a type
    this test cannot read fails it.
    """
    if cpp_type.endswith("[]"):
        return f"[{_cpp_jni_type(cpp_type[:-2].strip(), classes)}"
    namespace, _, name = cpp_type.rpartition("::")
    if namespace == "QtJniTypes" and name in classes:
        return f"L{classes[name]};"
    if cpp_type not in _CPP_JNI_TYPES:
        raise ValueError(f"unknown C++ type {cpp_type!r}")
    return _CPP_JNI_TYPES[cpp_type]


def _cpp_signature(returns: str, arguments: Iterable[str], classes: dict[str, str]) -> str:
    """JNI signature that Qt derives from the return and argument types of a method.

    A type _cpp_jni_type() cannot read replaces the signature with ``<unknown C++ type ...>``,
    which no Java signature equals.
    """
    try:
        descriptors = [_cpp_jni_type(cpp_type, classes) for cpp_type in arguments]
        return f"({''.join(descriptors)}){_cpp_jni_type(returns, classes)}"
    except ValueError as error:
        return f"<{error}>"


def cpp_declarations(source: str, declaration: re.Pattern[str]) -> list[tuple[str, str, str]]:
    """(C++ name, Java name, JNI signature) of each Java method C++ declares with CPP_METHOD.

    With CPP_FIELD for *declaration*, of each Java field instead, whose signature is its JNI
    type.
    """
    source = _code(source, strings=True)
    classes = {match["type"]: match["name"] for match in _CPP_JNI_CLASS.finditer(source)}
    declared = []
    for match in declaration.finditer(source):
        returns, *arguments = (cpp_type.strip() for cpp_type in match["types"].split(","))
        signature = _cpp_signature(returns, arguments, classes)
        if declaration is CPP_FIELD:
            # A field is declared like a method that takes nothing and returns its type.
            signature = signature.removeprefix("()")
        declared.append((match["handle"], match["name"], signature))
    return declared


def cpp_handwritten_methods(source: str, *, native: bool) -> list[tuple[str, str]]:
    """(name, JNI signature) of the Java methods C++ calls by a signature written by hand.

    With *native*, of the native methods it registers under one instead.
    """
    return [
        (match["name"], match["signature"])
        for match in _CPP_HANDWRITTEN_METHOD.finditer(_code(source, strings=True))
        if bool(match["native"]) == native
    ]


def _cpp_native_signature(returns: str, parameters: str) -> str:
    """JNI signature that Qt derives from the return and parameter types of a native function.

    *parameters* are those after the JNI environment and the Java class, such as
    ``, jlong token, jbyteArray data``.
    """
    declarations = [part.split() for part in parameters.split(",") if part.strip()]
    types = [next(word for word in words if word != "const") for words in declarations]
    return _cpp_signature(returns, types, {})


def cpp_natives(source: str) -> list[tuple[str, str]]:
    """(Java name, JNI signature) of each function C++ registers as a native method.

    The name is the one Q_DECLARE_JNI_NATIVE_METHOD gives the function or, as for Qt, the
    function's own. The signature is the one Qt derives from each declaration of the function; a
    function this test cannot find gets ``<no C++ function ...>`` instead, which no Java
    signature equals.
    """
    source = _code(source, strings=False)
    names = {match["function"]: match["name"] for match in _CPP_NATIVE_NAME.finditer(source)}
    declared: dict[str, set[str]] = {}
    for match in _CPP_NATIVE_FUNCTION.finditer(source):
        signature = _cpp_native_signature(match["returns"], match["parameters"])
        declared.setdefault(match["name"], set()).add(signature)
    return [
        (names.get(function) or function, signature)
        for function in _CPP_NATIVE_REGISTRATION.findall(source)
        for signature in sorted(
            declared.get(function, {f"<no C++ function {function}(JNIEnv*, jclass, ...)>"})
        )
    ]


def _cpp_unnamed_signatures(source: str) -> list[str]:
    """JNI signature literals that no method name precedes, which nothing can check."""
    return _JNI_SIGNATURE_LITERAL.findall(
        _CPP_HANDWRITTEN_METHOD.sub("", _code(source, strings=True))
    )


def _java_classes(source: str) -> tuple[dict[str, str], str]:
    """Binary names of the classes the source declares, imports or gets from java.lang.

    Also returns the prefix of its own package, whose other classes it names without an import.
    """
    classes = {name: f"java/lang/{name}" for name in _JAVA_LANG}
    classes.update(
        (name, f"{package}.{name}".replace(".", "/"))
        for package, name in _JAVA_IMPORT.findall(source)
    )
    package = _JAVA_PACKAGE.search(source)
    prefix = f"{package[1].replace('.', '/')}/" if package else ""
    declared = _JAVA_TYPE_DECLARATION.findall(source)
    for name in declared:
        classes[name] = prefix + (name if name == declared[0] else f"{declared[0]}${name}")
    return classes, prefix


def _jni_type(java_type: str, classes: dict[str, str], package: str) -> str:
    """JNI descriptor of a Java type such as ``long``, ``byte[]`` or ``QGCUsbSerialResult...``.

    Raises ValueError for anything that is neither a primitive nor a class name, so that a
    type this test cannot read fails it.
    """
    dimensions = java_type.count("[") + java_type.count("...")
    name = re.sub(r"\[|\]|\.\.\.|\s", "", java_type)
    if name in _JNI_PRIMITIVES:
        return "[" * dimensions + _JNI_PRIMITIVES[name]
    match = _JAVA_CLASS.fullmatch(name)
    if not match:
        raise ValueError(f"unknown Java type {name!r}")
    if match["package"]:
        outer = match["package"].replace(".", "/") + match["outer"]
    else:
        outer = classes.get(match["outer"], package + match["outer"])
    return "[" * dimensions + f"L{outer}{match['nested'].replace('.', '$')};"


def _parameter_type(parameter: str) -> str:
    """Type of a parameter declaration such as ``final byte[] data``."""
    words = [word for word in parameter.split() if word != "final" and not word.startswith("@")]
    return "".join(words[:-1])


def java_methods(source: str) -> list[_JavaMethod]:
    """Every method the Java source declares with a modifier, with its JNI signature.

    A type _jni_type() cannot read replaces the signature with ``<unknown Java type ...>``,
    which no C++ signature equals.
    """
    source = _code(source, strings=False)
    # Nested type arguments take one pass per level.
    while (erased := _JAVA_GENERICS.sub("", source)) != source:
        source = erased
    classes, package = _java_classes(source)
    methods = []
    for match in _JAVA_METHOD.finditer(source):
        parameters = [part for part in match["parameters"].split(",") if part.strip()]
        try:
            arguments = [_jni_type(_parameter_type(part), classes, package) for part in parameters]
            signature = f"({''.join(arguments)}){_jni_type(match['returns'], classes, package)}"
        except ValueError as error:
            signature = f"<{error}>"
        methods.append(_JavaMethod(match["name"], signature, frozenset(match["modifiers"].split())))
    return methods


def _signatures(methods: Iterable[tuple[str, str]]) -> dict[str, set[str]]:
    by_name: dict[str, set[str]] = {}
    for name, signature in methods:
        by_name.setdefault(name, set()).add(signature)
    return by_name


def _listed(signatures: set[str]) -> str:
    return ", ".join(sorted(signatures))


def _disagreement(name: str, verb: str, cpp: set[str], kind: str, java: set[str]) -> str:
    declared = f"{kind} {_listed(java)}" if java else f"no {kind} method of that name"
    return f"{name}: C++ {verb} {_listed(cpp)}, but Java declares {declared}"


def _misnamed(declared: Iterable[tuple[str, str, str]], kind: str) -> list[str]:
    """Describe each declaration that C++ names for another Java method or field than it binds."""
    return [
        f"{handle}: C++ declares it for the Java {kind} {name}, so what uses {handle} gets {name}"
        for handle, name, _ in declared
        if handle != name
    ]


def binding_problems(cpp_source: str, java_source: str) -> list[str]:
    """Describe each disagreement between the C++ method declarations and the Java ones."""
    declared_in_cpp = cpp_declarations(cpp_source, CPP_METHOD)
    bound = _signatures((name, signature) for _, name, signature in declared_in_cpp)
    handwritten = cpp_handwritten_methods(cpp_source, native=True)
    registered = _signatures([*cpp_natives(cpp_source), *handwritten])
    methods = java_methods(java_source)
    public_static = _signatures(
        (method.name, method.signature)
        for method in methods
        if {"public", "static"} <= method.modifiers
    )
    native = _signatures(
        (method.name, method.signature) for method in methods if "native" in method.modifiers
    )

    # Methods this test stopped finding would have nothing to disagree with.
    problems = [
        f"C++ has the JNI signature {literal} without a method name before it, so nothing checks it"
        for literal in _cpp_unnamed_signatures(cpp_source)
    ]
    if not bound:
        problems.append("C++ declares no Java method with its JNI types")
    if not registered:
        problems.append("C++ registers no native method")
    problems.extend(
        f"{name}: C++ registers the JNI signature {signature} written by hand, so nothing checks "
        "it against the parameters of its function"
        for name, signature in handwritten
    )
    problems.extend(
        f"{name}: C++ binds the JNI signature {signature} written by hand, so nothing checks it "
        "against the arguments of its calls"
        for name, signature in cpp_handwritten_methods(cpp_source, native=False)
    )
    problems.extend(_misnamed(declared_in_cpp, "method"))
    declared_natives = len(re.findall(r"\bnative\b", _code(java_source, strings=False)))
    read_natives = sum("native" in method.modifiers for method in methods)
    if declared_natives != read_natives:
        problems.append(
            f"Java declares {declared_natives} native methods, of which this test can read "
            f"{read_natives}"
        )
    for name, signatures in bound.items():
        declared = public_static.get(name, set())
        if not signatures <= declared:
            problems.append(
                _disagreement(name, "binds", signatures - declared, "public static", declared)
            )
    for name, signatures in registered.items():
        declared = native.get(name, set())
        if signatures != declared:
            problems.append(_disagreement(name, "registers", signatures, "native", declared))
    problems.extend(
        f"{name}: Java declares native {_listed(signatures)}, but C++ does not register it, "
        "so its first call throws UnsatisfiedLinkError"
        for name, signatures in native.items()
        if name not in registered
    )
    return problems


def field_problems(cpp_source: str, java_source: str) -> list[str]:
    """Describe each field C++ reads that the Java class does not declare with that type."""
    declared_in_cpp = cpp_declarations(cpp_source, CPP_FIELD)
    read = {name: jni_type for _, name, jni_type in declared_in_cpp}
    # Fields this test stopped finding would have nothing to disagree with.
    problems = [
        f"{match['name']}: C++ reads the JNI type {match['type']} written by hand, so nothing "
        "checks it against the type its value is read as"
        for match in _CPP_HANDWRITTEN_FIELD.finditer(_code(cpp_source, strings=True))
    ]
    if not read:
        problems.append("C++ declares no Java field with its JNI type")
    problems.extend(_misnamed(declared_in_cpp, "field"))
    java_source = _code(java_source, strings=False)
    classes, package = _java_classes(java_source)
    declared = {}
    for match in _JAVA_FIELD.finditer(java_source):
        try:
            declared[match["name"]] = _jni_type(match["type"], classes, package)
        except ValueError as error:
            declared[match["name"]] = f"<{error}>"
    problems.extend(
        f"{name}: C++ reads {jni_type}, but Java declares "
        + (
            f"public final {declared[name]}"
            if name in declared
            else "no public final field of that name"
        )
        for name, jni_type in read.items()
        if declared.get(name) != jni_type
    )
    return problems


def _integer(expression: str) -> int | None:
    """Value of an integer literal or of a product of them such as ``16 * 1024``, else None."""
    try:
        return math.prod(int(factor, 0) for factor in expression.split("*"))
    except ValueError:
        return None


def _camel_case(constant: str) -> str:
    """The name C++ gives a Java constant: ``DeviceNotFound`` for ``DEVICE_NOT_FOUND``."""
    return "".join(word.capitalize() for word in constant.split("_"))


def cpp_enumerators(header: str, enum: str) -> dict[str, int | None]:
    """Value of each enumerator of a C++ enum, None where this test cannot read it.

    An enumerator without a value has the one after that of the enumerator before it, or 0.
    """
    declaration = re.search(
        rf"\benum\s+(?:class\s+)?{enum}{_CPP_ENUM_BODY}", _code(header, strings=False)
    )
    enumerators: dict[str, int | None] = {}
    implicit: int | None = 0
    for name, value in _CPP_ENUMERATOR.findall(declaration["enumerators"] if declaration else ""):
        number = _integer(value) if value else implicit
        enumerators[name] = number
        implicit = None if number is None else number + 1
    return enumerators


def java_int_constants(source: str) -> dict[str, int | None]:
    """Value of each int constant the Java source declares, None where _integer() cannot read it."""
    constants = _JAVA_INT_CONSTANT.findall(_code(source, strings=False))
    return {name: _integer(value) for name, value in constants}


def java_switch_codes(source: str, method: str) -> dict[str, int | None]:
    """Code that a Java method gives each constant of an enum in a switch like _JAVA_SWITCH.

    None where _integer() cannot read the code, and nothing unless this reads every case.
    """
    switch = re.search(_JAVA_SWITCH.format(method=method), _code(source, strings=False))
    cases = switch["cases"] if switch else ""
    codes = {name: _integer(value) for name, value in _JAVA_SWITCH_CASE.findall(cases)}
    return codes if len(codes) == len(_SWITCH_LABEL.findall(cases)) else {}


def _value_problems(
    cpp: Mapping[str, int | None],
    java: Mapping[str, int | None],
    constants: Mapping[str, str] | None = None,
) -> list[str]:
    """Describe each value that C++ and Java do not share.

    *cpp* has the value of each C++ name, *java* that of each Java constant, and *constants* the
    Java constant of a C++ name: without it, the constant that _camel_case() turns into the name.
    """
    problems = [
        f"{name}: this test cannot read its value in {language}"
        for language, values in (("C++", cpp), ("Java", java))
        for name, value in values.items()
        if value is None
    ]
    if problems:
        return problems
    if constants is None:
        constants = {_camel_case(constant): constant for constant in java}
    for name, value in cpp.items():
        constant = constants.get(name)
        if constant is None or constant not in java:
            missing = constant or "constant of that name"
            problems.append(f"{name}: C++ has {value}, but Java declares no {missing}")
        elif java[constant] != value:
            problems.append(f"{name}: C++ has {value}, but Java has {constant} = {java[constant]}")
    names = {constant: name for name, constant in constants.items()}
    problems.extend(
        f"{constant}: Java has {value}, but C++ declares no {names.get(constant) or 'name for it'}"
        for constant, value in java.items()
        if names.get(constant) not in cpp
    )
    return problems


def shared_value_problems(cpp_header: str, enum: str, java_source: str) -> list[str]:
    """Describe each value that a C++ enum class and a Java class's int constants do not share.

    AndroidSerial::Result has the constants of QGCUsbSerialResult, and
    AndroidSerial::ResourceErrorReason those of QGCUsbSerialResourceError.
    """
    cpp = cpp_enumerators(cpp_header, enum)
    java = java_int_constants(java_source)
    # Values this test stopped finding or reading would have nothing to disagree with.
    problems = []
    if not cpp:
        problems.append(f"C++ declares no enumerator of enum class {enum}")
    if not java:
        problems.append("Java declares no int constant")
    return problems or _value_problems(cpp, java)


def flow_control_problems(cpp_header: str, java_source: str) -> list[str]:
    """Describe each flow control that C++ and Java give different codes.

    AndroidSerial::FlowControl numbers them for C++, and flowControlCode() in QGCUsbSerialManager
    for Java, also where it looks up the flow control of a code that C++ sent.
    """
    cpp = cpp_enumerators(cpp_header, "FlowControl")
    java = java_switch_codes(java_source, "flowControlCode")
    problems = []
    if not cpp:
        problems.append("C++ declares no enumerator of enum class FlowControl")
    if not java:
        problems.append("Java declares no flowControlCode() with a switch this test can read")
    return problems or _value_problems(cpp, java)


def cpp_array(source: str, name: str) -> list[str]:
    """Elements of a C++ array declared like _CPP_ARRAY, each without its scope."""
    declaration = re.search(_CPP_ARRAY.format(name=name), _code(source, strings=False))
    elements = declaration["elements"].split(",") if declaration else []
    return [element.rpartition("::")[2].strip() for element in elements if element.strip()]


def control_line_problems(cpp_source: str, java_source: str) -> list[str]:
    """Describe each control line that C++ and Java give different codes.

    Java sends the code that controlLineCode() in QGCUsbSerialManager gives a line, and C++ takes
    it for the signal at that index of kSignals in AndroidSerialJni.cc.
    """
    cpp = {signal: code for code, signal in enumerate(cpp_array(cpp_source, "kSignals"))}
    java = java_switch_codes(java_source, "controlLineCode")
    problems = []
    if not cpp:
        problems.append("C++ declares no kSignals with elements this test can read")
    if not java:
        problems.append("Java declares no controlLineCode() with a switch this test can read")
    return problems or _value_problems(cpp, java, _CONTROL_LINES)


def result_range_problems(cpp_source: str, cpp_header: str) -> list[str]:
    """Describe each result that C++ takes for no result when a Java command returns it.

    callJavaCommand() in AndroidSerialJni.cc turns such a value into Result::Failed.
    """
    codes = cpp_enumerators(cpp_header, "Result")
    bounds = dict(_CPP_RESULT_BOUND.findall(_code(cpp_source, strings=False)))
    greatest = codes.get(bounds.get(">", ""))
    least = codes.get(bounds.get("<", ""))
    if greatest is None or least is None:
        return ["C++ checks what Java returns against no range of results this test can read"]
    return [
        f"{name}: C++ takes {value} from Java for no result, only {least} to {greatest}"
        for name, value in codes.items()
        if value is not None and not least <= value <= greatest
    ]


def _constant(source: str, name: str) -> int | None:
    """Value of a constant declared like ``constexpr jsize kLimit = 16 * 1024;``.

    None if the source does not declare it or _integer() cannot read its value.
    """
    declaration = re.search(rf"\b{name}\s*=(?!=)([^;]*);", _code(source, strings=False))
    return _integer(declaration[1]) if declaration else None


def read_buffer_problems(cpp_source: str, java_source: str) -> list[str]:
    """Describe why a read that fills Java's buffer may not reach C++ whole."""
    limit = _constant(cpp_source, "kMaxNativePayloadBytes")
    size = _constant(java_source, "READ_BUF_SIZE")
    problems = []
    if limit is None:
        problems.append("C++ declares no kMaxNativePayloadBytes with a value this test can read")
    if size is None:
        problems.append("Java declares no READ_BUF_SIZE with a value this test can read")
    if limit is not None and size is not None and size > limit:
        problems.append(
            f"Java passes reads of up to READ_BUF_SIZE = {size} bytes to C++, which truncates "
            f"them to kMaxNativePayloadBytes = {limit}"
        )
    return problems


def string_constant(source: str, name: str) -> str | None:
    """Text of a string constant, None if the source does not declare it with one string literal.

    C++ declares it like ``constexpr QLatin1String kPrefix("usb:");`` and Java like
    ``static final String PREFIX = "usb:";``.
    """
    declaration = re.search(
        rf'\b{name}\s*[=({{]\s*"((?:\\.|[^"\\\n])*)"\s*[)}}]?\s*;', _code(source, strings=True)
    )
    return declaration[1] if declaration else None


def stable_name_prefix_problems(cpp_source: str, java_source: str) -> list[str]:
    """Describe why C++ may not tell a stable port name that Java built from a device node."""
    cpp = string_constant(cpp_source, "kStableUsbNamePrefix")
    java = string_constant(java_source, "STABLE_NAME_PREFIX")
    problems = []
    if cpp is None:
        problems.append("C++ declares no kStableUsbNamePrefix with a text this test can read")
    if java is None:
        problems.append("Java declares no STABLE_NAME_PREFIX with a text this test can read")
    if cpp is not None and java is not None and cpp != java:
        problems.append(
            f'Java starts a stable port name with STABLE_NAME_PREFIX = "{java}", but C++ takes a '
            f'name for one that starts with kStableUsbNamePrefix = "{cpp}"'
        )
    return problems


def cpp_switch_values(source: str, function: str, port_header: str) -> dict[str, int | None]:
    """Number that a C++ function like _CPP_SWITCH sends for each value of a QSerialPort enum.

    Where it sends the value itself, as ``static_cast<jint>(dataBits)``, the number is the one
    the enumerator has in *port_header*. None where this test cannot read the number, and nothing
    unless it reads every label of the switch.
    """
    switch = re.search(_CPP_SWITCH.format(function=function), _code(source, strings=False))
    if not switch:
        return {}
    itself = re.compile(rf"\s*static_cast\s*<\s*jint\s*>\s*\(\s*{switch['operand']}\s*\)\s*")
    enumerators = cpp_enumerators(port_header, switch["enum"])
    values: dict[str, int | None] = {}
    for case in _CPP_SWITCH_CASE.finditer(switch["cases"]):
        for name in _CPP_CASE_LABEL.findall(case["labels"]):
            if itself.fullmatch(case["value"]):
                values[name] = enumerators.get(name)
            else:
                values[name] = _integer(case["value"])
    return values if len(values) == len(_SWITCH_LABEL.findall(switch["cases"])) else {}


def java_library_constants(source: str) -> dict[str, int | None]:
    """Number a Java unit test states of each constant that _JAVA_LIBRARY_CONSTANT reads.

    None where _integer() cannot read it.
    """
    stated = _JAVA_LIBRARY_CONSTANT.finditer(_code(source, strings=False))
    return {match["name"]: _integer(match["value"]) for match in stated}


def serial_parameter_problems(cpp_source: str, port_header: str, java_test: str) -> list[str]:
    """Describe each number C++ sends for data bits, stop bits or parity that is not the library's.

    Java hands the numbers to the library as they are. This test cannot read the library, so it
    compares them with the numbers that the Java unit test states of the library's constants.
    """
    cpp: dict[str, int | None] = {}
    problems = []
    for function in ("toJavaDataBits", "toJavaStopBits", "toJavaParity"):
        sent = cpp_switch_values(cpp_source, function, port_header)
        if not sent:
            problems.append(f"C++ declares no {function}() with a switch this test can read")
        cpp.update(sent)
    java = java_library_constants(java_test)
    if not java:
        problems.append("Java states no number of UsbSerialPort for data bits, stop bits or parity")
    return problems or _value_problems(cpp, java, _LIBRARY_CONSTANTS)
