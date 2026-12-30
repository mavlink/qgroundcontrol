#include "LabelledFactBrowseTest.h"

#include <memory>

#include <QtQuick/QQuickItem>

#include "Fact.h"
#include "FactMetaData.h"
#include "QGCFileDialogController.h"

namespace {

constexpr int kContainerWidth = 300;

constexpr const char* kBrowseInContainerQml = R"(
import QtQuick
import QtQuick.Layouts
import QGroundControl.FactControls

ColumnLayout {
    id: root
    width: 300
    property var testFact

    LabelledFactBrowse {
        objectName: "browse"
        Layout.fillWidth: true
        label: "Path"
        fact: root.testFact
    }
}
)";

}  // namespace

void LabelledFactBrowseTest::_longPathStaysWithinContainer_test()
{
    Fact fact(0, QStringLiteral("SavePath"), FactMetaData::valueTypeString);
    fact.setRawValue(QString(120, QLatin1Char('x')));

    const auto container = createQml(QByteArray(kBrowseInContainerQml), {{QStringLiteral("testFact"), QVariant::fromValue(&fact)}});
    QVERIFY(container);

    const auto* const browse = container->findChild<QQuickItem*>(QStringLiteral("browse"));
    QVERIFY(browse);

    for (const QQuickItem* child : browse->childItems()) {
        QVERIFY2(child->x() + child->width() <= kContainerWidth,
                 qPrintable(QStringLiteral("a browse control child ends at %1, past the %2 px container").arg(child->x() + child->width()).arg(kContainerWidth)));
    }
}

void LabelledFactBrowseTest::_chosenFileCanBeCleared_test()
{
    Fact fact(0, QStringLiteral("FilePath"), FactMetaData::valueTypeString);
    fact.setRawValue(QString());

    const auto container = createQml(QByteArray(kBrowseInContainerQml), {{QStringLiteral("testFact"), QVariant::fromValue(&fact)}});
    QVERIFY(container);

    auto* const browse = container->findChild<QQuickItem*>(QStringLiteral("browse"));
    auto* const browseButton = container->findChild<QQuickItem*>(QStringLiteral("factBrowseButton"));
    auto* const clearButton = container->findChild<QQuickItem*>(QStringLiteral("factBrowseClearButton"));
    QVERIFY(browse && browseButton && clearButton);
    QVERIFY(browse->setProperty("selectFolder", false));
    QVERIFY(!clearButton->isVisible());

    const QString filePath = QStringLiteral("/buildings.osm");
    QGCFileDialogController::setTestNextFileForAccept(filePath);
    QVERIFY(QMetaObject::invokeMethod(browseButton, "clicked"));
    QCOMPARE(fact.rawValue().toString(), filePath);
    QVERIFY(clearButton->isVisible());

    QVERIFY(QMetaObject::invokeMethod(clearButton, "clicked"));
    QCOMPARE(fact.rawValue().toString(), QString());
    QVERIFY(!clearButton->isVisible());
}

UT_REGISTER_TEST(LabelledFactBrowseTest)
