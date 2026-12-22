# GDB Pretty Printers for Qt 6

Displays Qt types readably in GDB: `QString`, `QByteArray`, `QList`, `QVector`, `QMap`, `QHash`, `QPoint(F)`,
`QSize(F)`, `QRect(F)`, `QVariant`, `QUrl`, and `QSharedPointer`.

For one session:

```gdb
source /path/to/qgroundcontrol/tools/debuggers/gdb-pretty-printers/qt6.py
```

Permanently, add to `~/.gdbinit`:

```gdb
python
import sys
sys.path.insert(0, '/path/to/qgroundcontrol/tools/debuggers/gdb-pretty-printers')
from qt6 import register_qt_printers
register_qt_printers(None)
end
```

- VS Code: the launch template (`.vscode/launch.default.json`) only enables GDB's built-in pretty-printing,
  so use the `~/.gdbinit` setup.
- `QMap` prints through GDB's libstdc++ `std::map` printer. `QVariant` shows only the type name without debug
  info for the stored type; `QUrl` needs QtCore debug symbols.
- LLDB is not supported here. Qt Creator ships its own helpers
  (`share/qtcreator/debugger/lldbbridge.py`).
