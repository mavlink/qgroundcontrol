"""Deterministic, invented test data serialized by the pinned independent oracles."""

from pynmeagps import NMEAMessage
from pysbf2 import SBFMessage
from pyubx2 import GET, SET, SET_LAYER_RAM, TXN_NONE, UBXMessage


def synthetic_fixtures() -> dict[str, bytes]:
    def ubx(group, name, **fields):
        return UBXMessage(group, name, GET, **fields).serialize()

    def nmea(talker, name, **fields):
        return NMEAMessage(talker, name, GET, time="120000.125", **fields).serialize()

    def sbf(name, **fields):
        return SBFMessage(name, **{"TOW": 123000, "WNc": 2200, **fields}).serialize()

    pvt = {
        "Type": 4,
        "Latitude": 0.125,
        "Longitude": -0.25,
        "Height": 123.5,
        "Undulation": -12.25,
        "Vn": -3.0,
        "Ve": 4.0,
        "Vu": 0.5,
        "COG": 270.0,
        "NrSV": 17,
        "HAccuracy": 120,
        "VAccuracy": 340,
    }
    dop = {"HDOP": 125, "VDOP": 250}
    covariance = {"Cov_VnVn": 0.04, "Cov_VeVe": 0.09, "Cov_VuVu": 0.16}
    attitude = {"Mode": 2, "Heading": 270.0}
    attitude_covariance = {"Cov_HeadHead": 2.25}

    def epoch(position, dilution, velocity_covariance, euler, euler_covariance):
        return b"".join(
            sbf(name, **fields)
            for name, fields in (
                ("PVTGeodetic", position),
                ("DOP", dilution),
                ("VelCovGeodetic", velocity_covariance),
                ("AttEuler", euler),
                ("AttCovEuler", euler_covariance),
            )
        )

    utc = {
        "iTOW": 123000,
        "year": 2024,
        "month": 3,
        "day": 1,
        "hour": 0,
        "min": 0,
        "sec": 0,
        "nano": -250000000,
        "validTOW": 1,
        "validWKN": 1,
        "validUTC": 1,
    }
    navigation = {
        "year": 2024,
        "month": 2,
        "day": 29,
        "hour": 23,
        "min": 59,
        "second": 58,
        "validDate": 1,
        "validTime": 1,
        "fullyResolved": 1,
        "nano": -250000000,
        "fixType": 3,
        "gnssFixOk": 1,
        "diffSoln": 1,
        "numSV": 21,
        "lon": 123.4567891,
        "lat": -12.3456789,
        "height": -45678,
        "hMSL": 56789,
        "hAcc": 1234,
        "vAcc": 2345,
        "velN": 3456,
        "velE": 4567,
        "velD": -678,
        "gSpeed": 5727,
        "headMot": 270.125,
        "sAcc": 987,
        "headAcc": 1.25,
        "pDOP": 1.5,
    }

    def navigation_epoch(tow, high_precision=None, **changes):
        position = ubx("NAV", "NAV-PVT", iTOW=tow, **{**navigation, **changes})
        if high_precision:
            position += ubx("NAV", "NAV-HPPOSLLH", iTOW=tow, **high_precision)
        dop = ubx("NAV", "NAV-DOP", iTOW=tow, gDOP=1.1, pDOP=1.2, tDOP=1.3, vDOP=1.44, hDOP=0.77)
        return position + dop + ubx("NAV", "NAV-EOE", iTOW=tow)

    relative = {
        "version": 1,
        "relPosHeading": 123.45678,
        "accHeading": 0.4321,
        "gnssFixOK": 1,
        "diffSoln": 1,
        "relPosValid": 1,
        "carrSoln": 2,
        "isMoving": 1,
        "relPosHeadingValid": 1,
    }
    # An ECEF position in centimetres, with the remainder in 0.1 mm.
    survey = {
        "meanX": 438447283,
        "meanY": -442292786,
        "meanZ": 137139416,
        "meanXHP": 12,
        "meanYHP": -34,
        "meanZHP": 56,
        "obs": 654,
    }
    # The base position the receiver is told to hold; latitude and longitude have a remainder in 1e-9 degrees and
    # the height one in 0.1 mm.
    fixed_base = {
        "rcvrMode": 2,
        "lla": 1,
        "ecefXOrLat": -123456789,
        "ecefXOrLatHP": -87,
        "ecefYOrLon": 1234567891,
        "ecefYOrLonHP": 23,
        "ecefZOrAlt": -4567,
        "ecefZOrAltHP": -89,
        "fixedPosAcc": 12500,
    }
    gga = {
        "lat": 0.0,
        "lon": 0.0,
        "quality": 1,
        "numSV": 0,
        "HDOP": 0.0,
        "alt": 0.0,
        "altUnit": "M",
        "sep": 0.0,
        "sepUnit": "M",
        "diffAge": "",
        "diffStation": "",
    }
    return {
        "synthetic-integrity.ubx": b"".join(
            (
                ubx("NAV", "NAV-STATUS", iTOW=123000, gpsFix=3, spoofDetState=2),
                ubx(
                    "MON",
                    "MON-RF",
                    version=0,
                    nBlocks=2,
                    blockId_01=0,
                    jammingState_01=2,
                    antStatus_01=2,
                    noisePerMS_01=1234,
                    agcCnt_01=5678,
                    jamInd_01=91,
                    blockId_02=1,
                    jammingState_02=1,
                    antStatus_02=4,
                    noisePerMS_02=9012,
                    agcCnt_02=3456,
                    jamInd_02=17,
                ),
                ubx("RXM", "RXM-RTCM", version=2, msgUsed=2, crcFailed=0, msgType=1077),
                ubx("RXM", "RXM-RTCM", version=2, msgUsed=1, crcFailed=1, msgType=1087),
                ubx("MON", "MON-HW", noisePerMS=4321, aStatus=3, aPower=1, jammingState=1),
                ubx("SEC", "SEC-SIG", version=1, jamDetEnabled=1, jammingState=3),
                ubx(
                    "SEC",
                    "SEC-SIG",
                    version=2,
                    jamDetEnabled=1,
                    jammingState=2,
                    spfDetEnabled=1,
                    spoofingState=1,
                    jamNumCentFreqs=1,
                    centFreq_01=1575420,
                    jammed_01=1,
                ),
            )
        ),
        "synthetic-navigation.ubx": b"".join(
            (
                navigation_epoch(1000, carrSoln=1),
                navigation_epoch(
                    2000,
                    carrSoln=2,
                    high_precision={
                        "lon": -45.2500001,
                        "_HPlon": -23e-9,
                        "lat": 12.5000002,
                        "_HPlat": 87e-9,
                        "height": 34567,
                        "_HPheight": -0.4,
                        "hMSL": 45678,
                        "_HPhMSL": 0.6,
                        "hAcc": 14.1,
                        "vAcc": 23.4,
                    },
                ),
                navigation_epoch(3000, fullyResolved=0),
            )
        ),
        "synthetic-survey.ubx": b"".join(
            ubx("NAV", "NAV-SVIN", iTOW=123000, **survey, **progress)
            for progress in (
                {"dur": 321, "meanAcc": 23456, "active": 1},
                {"dur": 600, "meanAcc": 12345, "valid": 1},
            )
        ),
        "synthetic-base-commands.ubx": b"".join(
            message.serialize()
            for message in (
                UBXMessage(
                    "CFG", "CFG-TMODE3", SET, rcvrMode=1, svinMinDur=321, svinAccLimit=12500
                ),
                UBXMessage("CFG", "CFG-TMODE3", SET, **fixed_base),
                UBXMessage.config_set(
                    SET_LAYER_RAM,
                    TXN_NONE,
                    [
                        ("CFG_TMODE_MODE", fixed_base["rcvrMode"]),
                        ("CFG_TMODE_POS_TYPE", fixed_base["lla"]),
                        ("CFG_TMODE_LAT", fixed_base["ecefXOrLat"]),
                        ("CFG_TMODE_LAT_HP", fixed_base["ecefXOrLatHP"]),
                        ("CFG_TMODE_LON", fixed_base["ecefYOrLon"]),
                        ("CFG_TMODE_LON_HP", fixed_base["ecefYOrLonHP"]),
                        ("CFG_TMODE_HEIGHT", fixed_base["ecefZOrAlt"]),
                        ("CFG_TMODE_HEIGHT_HP", fixed_base["ecefZOrAltHP"]),
                        ("CFG_TMODE_FIXED_POS_ACC", fixed_base["fixedPosAcc"]),
                    ],
                ),
            )
        ),
        # A moving base solution, then what QGC must not take for the heading of the vehicle: an ordinary rover, a float
        # solution, a solution without a fix, and a heading the receiver marks invalid.
        "synthetic-heading.ubx": b"".join(
            ubx("NAV", "NAV-RELPOSNED", iTOW=123000, **{**relative, **changes})
            for changes in (
                {},
                {"isMoving": 0},
                {"carrSoln": 1},
                {"gnssFixOK": 0},
                {"relPosHeadingValid": 0},
            )
        ),
        "synthetic-heading.nmea": b"".join(
            NMEAMessage("GN", name, GET, **fields).serialize()
            for name, fields in (
                ("HDT", {"headingT": 123.45, "headingTu": "T"}),
                ("HDT", {"headingT": "", "headingTu": "T"}),
                ("THS", {"headt": 234.56, "mi": "A"}),
                ("THS", {"headt": 234.56, "mi": "E"}),
                ("THS", {"headt": 234.56, "mi": "M"}),
                ("THS", {"headt": 234.56, "mi": "S"}),
                ("THS", {"headt": 234.56, "mi": "V"}),
            )
        ),
        # Each heading, and its accuracy in the block that follows: fixed, float, and an accuracy of another epoch.
        "synthetic-heading.sbf": b"".join(
            sbf("AttEuler", **{**attitude, **euler})
            + sbf("AttCovEuler", **{**attitude_covariance, **accuracy})
            for euler, accuracy in (
                ({}, {}),
                ({"Mode": 4, "Error": 4}, {"Cov_HeadHead": -2e10}),
                ({"Mode": 1}, {}),
                ({"Error": 1}, {}),
                ({"TOW": 124000}, {}),
            )
        ),
        # Without corrections, then the receiver's ranges 1, 3 and 11, and one beyond its last.
        "synthetic-correction-age.ubx": b"".join(
            navigation_epoch(123000 + 1000 * age, lastCorrectionAge=age)
            for age in (0, 1, 3, 11, 12)
        ),
        "synthetic-correction-age.sbf": b"".join(
            sbf("PVTGeodetic", **{**pvt, "TOW": 123000 + 1000 * index, "MeanCorrAge": age})
            for index, age in enumerate((65535, 0, 123))
        ),
        # The first receiver reports an age without using corrections.
        "synthetic-correction-age.nmea": b"".join(
            NMEAMessage(
                "GN",
                "GGA",
                GET,
                time=f"12000{index}",
                **{**gga, "quality": quality, "diffAge": age},
            ).serialize()
            for index, (quality, age) in enumerate(((1, 0.0), (4, 1.2), (5, "")))
        ),
        # Interference that is absent, canceled, and present in one of two bands; then each spoofing check, and both.
        "synthetic-rf-status.sbf": b"".join(
            sbf(
                "RFStatus",
                N=len(modes),
                SBLength=8,
                **flags,
                **{
                    f"{name}_{index:02}": value
                    for index, mode in enumerate(modes, 1)
                    for name, value in (
                        ("Frequency", 1575420000),
                        ("Bandwidth", 2000),
                        ("Mode", mode),
                        ("AntennaID", 1),
                    )
                },
            )
            for modes, flags in (
                ((), {}),
                ((1, 2), {}),
                ((8, 2), {}),
                ((), {"Misleading": 1}),
                ((), {"Inauthentic": 1}),
                ((), {"Misleading": 1, "Inauthentic": 1}),
            )
        ),
        # A powered antenna, an overcurrent, and an antenna that draws no current while output is lost.
        "synthetic-receiver-status.sbf": b"".join(
            sbf("ReceiverStatus", N=0, SBLength=4, **status)
            for status in (
                {"ActiveAntenna": 1},
                {"ActiveAntenna": 1, "AntennaError": 1},
                {"CongestionError": 1},
            )
        ),
        "synthetic-timeutc.ubx": b"".join(
            ubx("NAV", "NAV-TIMEUTC", **{**utc, **changes})
            for changes in ({}, {"validUTC": 0}, {"nano": 125000000})
        ),
        "synthetic-gga.nmea": b"".join(
            nmea(talker, "GGA", **{**gga, **changes})
            for talker, changes in (
                ("GN", {}),
                (
                    "GA",
                    {
                        "lat": 12.5,
                        "lon": -45.25,
                        "quality": 4,
                        "numSV": "",
                        "HDOP": "",
                        "alt": "",
                        "sep": "",
                    },
                ),
                (
                    "GL",
                    {
                        "lat": -12.5,
                        "lon": -45.25,
                        "quality": 5,
                        "numSV": 12,
                        "alt": -15.5,
                        "sep": -30.25,
                    },
                ),
                (
                    "GB",
                    {"lat": 12.5, "lon": 45.25, "quality": 2, "numSV": 8, "HDOP": 0.75, "sep": ""},
                ),
                ("GP", {"quality": 0}),
                ("GN", {"lat": "", "lon": "", "quality": 0, "numSV": ""}),
            )
        ),
        "synthetic-gst.nmea": b"".join(
            nmea(talker, "GST", stdLat=latitude, stdLong=longitude, stdAlt=altitude)
            for talker, latitude, longitude, altitude in (
                ("GN", 3.0, 4.0, 12.0),
                ("GA", 0.0, 0.0, 0.0),
                ("GB", "", 4.0, ""),
            )
        ),
        "synthetic-valid.sbf": epoch(pvt, dop, covariance, attitude, attitude_covariance),
        "synthetic-zero.sbf": epoch(
            {**dict.fromkeys(pvt, 0), "Type": 1, "2D": 1},
            dict.fromkeys(dop, 0),
            dict.fromkeys(covariance, 0),
            {"Mode": 1, "Heading": 0.0},
            {"Cov_HeadHead": 0.0},
        ),
        "synthetic-unavailable.sbf": epoch(
            {
                **pvt,
                "Type": 5,
                "Vn": -2e10,
                "COG": -2e10,
                "NrSV": 255,
                "HAccuracy": 65535,
                "VAccuracy": 65535,
            },
            {"HDOP": 65535, "VDOP": 65535},
            {"Error": 1, "Cov_VnVn": -2e10, "Cov_VeVe": -2e10, "Cov_VuVu": -2e10},
            {"Error": 128, "Mode": 0, "Heading": -2e10},
            {"Error": 128, "Cov_HeadHead": -2e10},
        ),
        "synthetic-error.sbf": sbf("PVTGeodetic", **{**pvt, "Error": 3, "NrSV": 0}),
        "synthetic-invalid-time.sbf": b"".join(
            sbf("PVTGeodetic", **pvt, **time)
            for time in ({"WNc": 65535}, {"TOW": 4294967295}, {"TOW": 604800000})
        ),
    }
