target_sources(
    QGCUnitTests
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/CannedNetwork.h
        ${CMAKE_CURRENT_SOURCE_DIR}/CoordFixtures.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/CoordFixtures.h
        ${CMAKE_CURRENT_SOURCE_DIR}/FileFixtures.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/FileFixtures.h
        ${CMAKE_CURRENT_SOURCE_DIR}/HealthReportFixtures.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/HealthReportFixtures.h
        ${CMAKE_CURRENT_SOURCE_DIR}/MissionFixtures.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/MissionFixtures.h
        ${CMAKE_CURRENT_SOURCE_DIR}/ProcessFixtures.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/ProcessFixtures.h
        ${CMAKE_CURRENT_SOURCE_DIR}/RAIIFixtures.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/RAIIFixtures.h
        ${CMAKE_CURRENT_SOURCE_DIR}/LocalHttpTestServer.cc
        ${CMAKE_CURRENT_SOURCE_DIR}/LocalHttpTestServer.h
)

target_include_directories(QGCUnitTests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
