// Macros that cppcheck cannot parse without a definition. tools/analyzers/cppcheck.py includes this before every file.
#pragma once

#define GST_CHECK_VERSION(major, minor, micro) 1
#define GST_PTR_FORMAT "p"
#define G_DEFINE_FINAL_TYPE(...)
#define G_GUINT64_FORMAT "lu"
#define MAVPACKED(...) __VA_ARGS__
#define QML_DECLARE_TYPE(...)
#define QML_NAMED_ELEMENT(...)
#define Q_APPLICATION_STATIC(Type, name, ...) static QGlobalStatic<Type> name;
#define Q_DECLARE_JNI_CLASS(...)
#define Q_DECLARE_JNI_NATIVE_METHOD_IN_CURRENT_SCOPE(...)
#define Q_DISABLE_COPY_MOVE(...)
#define Q_MOC_INCLUDE(...)
