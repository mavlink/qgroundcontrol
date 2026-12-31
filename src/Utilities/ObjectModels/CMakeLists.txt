# Registered with QML by the application (src/QmlControls/ObjectModelQmlTypes.h).
qt_add_library(
    QGCObjectModels STATIC
    ObjectItemModelBase.cc
    ObjectListModelBase.cc
    QmlObjectListModel.cc
)
set_target_properties(
    QGCObjectModels
    PROPERTIES
        AUTOMOC ON
)

target_link_libraries(
    QGCObjectModels
    PUBLIC Qt6::Core
    PRIVATE
        Qt6::Qml
        QGCLoggingCategory
)

target_sources(
    QGCObjectModels
    PUBLIC
        FILE_SET HEADERS
        FILES
            ObjectItemModelBase.h
            ObjectListModelBase.h
            QmlObjectListModel.h
)

if(COMMAND qgc_configure_local_targets)
    qgc_configure_local_targets()
endif()
