import QGroundControl
import QGroundControl.Viewer3D

ToolStripActionList {
    id: _root

    model: [
        Viewer3DShowAction { },
        GuidedActionTakeoff { },
        GuidedActionLand { },
        GuidedActionRTL { },
        GuidedActionPause { },
        FlyViewAdditionalActionsButton { },
        FlyViewGripperButton { }
    ]
}
