"""Readers of the C++ and Java sources for test_android_serial_jni_contract.py.

Each `*_problems` function describes every disagreement between the sources it is given, including
declarations it cannot read, so that the contract cannot pass by comparing nothing.
"""

from __future__ import annotations

import math
import re
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from collections.abc import Mapping

_LITERAL_OR_COMMENT = re.compile(r'"(?:\\.|[^"\\\n])*"|/\*.*?\*/|//[^\n]*', re.DOTALL)
# C++ declares each Java method it calls and each field it reads under its own name, as in
# `JavaMethod<jint, jlong> close{"close"};`.
_CPP_BINDING = re.compile(r'\bJava(?:Method|Field)\s*<[^<>;]*>\s*(\w+)\s*\{\s*"(\w+)"\s*\}')
# C++ gives a function the name of a Java native method, and registers the function.
_CPP_NATIVE_NAME = re.compile(
    r"\bQ_DECLARE_JNI_NATIVE_METHOD_IN_CURRENT_SCOPE\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)"
)
_CPP_NATIVE_REGISTRATION = re.compile(r"\bQ_JNI_NATIVE_SCOPED_METHOD\s*\(\s*(\w+)")
_JAVA_NATIVE = re.compile(r"\bnative\b[^;(]*\b(\w+)\s*\(")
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


def _code(source: str, *, strings: bool) -> str:
    """The source without its comments and, unless *strings*, with its string literals emptied."""

    def replacement(match: re.Match[str]) -> str:
        if not match[0].startswith('"'):
            return " "
        return match[0] if strings else '""'

    return _LITERAL_OR_COMMENT.sub(replacement, source)


def binding_name_problems(cpp_source: str, java_source: str) -> list[str]:
    """Describe each JNI binding that is wrong in a way AndroidSerial::selfTest() cannot see.

    The self-test finds a Java method or field that is missing or has another signature. It does
    not notice a declaration that binds another Java method of the same signature, or a native
    method that C++ never registers and the self-test never calls.
    """
    bindings = _CPP_BINDING.findall(_code(cpp_source, strings=True))
    names = dict(_CPP_NATIVE_NAME.findall(_code(cpp_source, strings=False)))
    registered = {
        names.get(function)
        for function in _CPP_NATIVE_REGISTRATION.findall(_code(cpp_source, strings=False))
    }
    natives = _JAVA_NATIVE.findall(_code(java_source, strings=False))
    # Names this test stopped finding would have nothing to disagree with.
    problems = []
    if not bindings:
        problems.append("C++ declares no Java method or field")
    if not natives:
        problems.append("Java declares no native method")
    problems.extend(
        f"{handle}: C++ binds it to the Java {name}" for handle, name in bindings if handle != name
    )
    problems.extend(
        f"{name}: Java declares it native, but C++ does not register it"
        for name in natives
        if name not in registered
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
