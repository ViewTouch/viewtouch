import QtQuick
import QtQuick.Shapes
import "IconPaths.js" as Icons

// One of the screens' icons (assets/icons: Lucide, ISC licence), drawn as
// lines on a 24 x 24 grid in one color: the words' color unless told.
// An unknown name draws nothing (a page may name an icon a later version
// dropped), and `known` says so.
Item {
    id: icon
    property string name
    property color color: Ui.text
    property real lineWidth: 2

    readonly property bool known: Icons.paths[name] !== undefined

    implicitWidth: Ui.px(24)
    implicitHeight: Ui.px(24)

    Shape {
        visible: icon.known
        anchors.centerIn: parent
        width: 24
        height: 24
        scale: Math.min(icon.width, icon.height) / 24
        preferredRendererType: Shape.CurveRenderer
        ShapePath {
            strokeColor: icon.color
            strokeWidth: icon.lineWidth
            fillColor: "transparent"
            capStyle: ShapePath.RoundCap
            joinStyle: ShapePath.RoundJoin
            PathSvg { path: Icons.paths[icon.name] ?? "" }
        }
    }
}
