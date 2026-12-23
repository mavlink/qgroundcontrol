#pragma once

#include "Compression.h"
#include "PortableTest.h"

/// Tests for Compression: file kind detection, the decompression of a single stream, and what all entry points
/// have in common. QGCArchiveExtractionTest covers archive extraction, and QGCCompressionJobTest the job.
class QGCCompressionTest : public PortableTest
{
    Q_OBJECT

private slots:
    // Kind of a file
    UT_PARAMETERIZED_TEST(_testKindFromName);
    UT_PARAMETERIZED_TEST(_testKindFromContent);
    void _testNameDoesNotChooseTheReader();

    // Single-file decompression
    UT_PARAMETERIZED_TEST(_testDecompressEveryFormat);
    UT_PARAMETERIZED_TEST(_testDecompressEmptyStream);
    UT_PARAMETERIZED_TEST(_testDecompressPlainInput);

    // Detected compression filter
    UT_PARAMETERIZED_TEST(_testDetectedFilterAfterFailure);

    // Edge cases and error handling
    UT_PARAMETERIZED_TEST(_testUnusableInput);
    UT_PARAMETERIZED_TEST(_testInputThatCannotSeek);
    void _testMessagesAreTranslated();
    void _testNoExternalDecompressors();
    UT_PARAMETERIZED_TEST(_testStreamWithoutItsDecoder);
    UT_PARAMETERIZED_TEST(_testLegacyLzmaStream);
    UT_PARAMETERIZED_TEST(_testStreamInsideStream);
    void _testLegacyLzmaRuleAgreesWithLibarchive();
    UT_PARAMETERIZED_TEST(_testTruncatedStream);
    UT_PARAMETERIZED_TEST(_testEveryPrefixOfAStream);
    UT_PARAMETERIZED_TEST(_testDamagedStreamHeader);
    UT_PARAMETERIZED_TEST(_testGzipChecksums);
    UT_PARAMETERIZED_TEST(_testGzipInsideStream);
    void _testDecompressDataToMemoryInPlace();
    void _testPlainDataIsShared();
    UT_PARAMETERIZED_TEST(_testUnwritableOutput);
    UT_PARAMETERIZED_TEST(_testOutputIsTheInput);
    UT_PARAMETERIZED_TEST(_testOutputIsReplacedOnlyWhenComplete);

    // Boundary conditions
    UT_PARAMETERIZED_TEST(_testSizeLimit);

private:
    /// Arguments for an entry point of Compression. Each entry point takes those it has parameters for
    struct Inputs
    {
        /// The archive or the compressed file. decompressDataToMemory() is given its content
        QString path = {};
        /// The directory to extract into, or the file to decompress to
        QString output = {};
        /// Largest size of what a single stream decompresses to (0 = far more than any test gives)
        qint64 maxBytes = 0;
    };

    /// What an entry point of Compression returns besides its outcome
    struct Results
    {
        /// From decompressDataToMemory() and decompressFileToMemory(), or what decompressFileToFile() wrote
        QByteArray data = {};
        bool wroteFile = false;  ///< Whether decompressFileToFile() left a file at its output path

        /// Whether nothing was returned or written, which is always so for an entry point that returns nothing else
        bool isEmpty() const { return data.isEmpty() && !wroteFile; }
    };

    /// Calls the entry point of Compression that a row of test data names: extractArchive, decompressFileToFile,
    /// decompressDataToMemory or decompressFileToMemory. decompressFileToFile needs Inputs::output
    /// @param results If not null, receives what the entry point returned. Output parameters are filled before the
    ///        call, so that a failure must empty them
    /// @return What the entry point returned
    static Compression::Outcome _call(const QString& api, const Inputs& inputs, Results* results = nullptr);

    /// Whether @a api decompresses a single stream, and not an archive
    static bool _isStreamEntryPoint(const QString& api) { return api != QLatin1String("extractArchive"); }
};
