#include "QmlObjectListModel.h"

int main()
{
    QObject object;
    QmlObjectListModel model;
    model.append(&object);
    return model.count() == 1 && model.removeOne(&object) == &object && model.isEmpty() ? 0 : 1;
}
