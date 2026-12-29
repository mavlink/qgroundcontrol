add_library(QGCCoordinateUnits INTERFACE)
add_library(QGC::CoordinateUnits ALIAS QGCCoordinateUnits)
target_sources(
    QGCCoordinateUnits
    INTERFACE
        FILE_SET HEADERS
        FILES
            CoordinateUnits.h
)
