import QtQuick

// Where a guest signs with a finger: lines as they're drawn, Clear to start
// again. strokes() gives them as the till keeps them: points on a pad 1000
// wide and 400 high, "x,y x,y;x,y ..." (a stroke to each ";").
Rectangle {
    id: pad
    objectName: "signaturePad"
    property color ink: "#10131a"
    property var lines: []          // [[{x, y}, ...], ...] in this pad's own size
    readonly property bool signed: lines.some(l => l.length > 1)
    color: "white"
    radius: height * 0.04

    function clear() { lines = []; canvas.requestPaint() }
    function strokes() {
        const sx = 1000 / Math.max(1, width), sy = 400 / Math.max(1, height)
        const out = []
        let size = 0
        for (const l of lines) {
            const pts = l.map(p => Math.round(Math.max(0, Math.min(999, p.x * sx))) + ","
                                 + Math.round(Math.max(0, Math.min(399, p.y * sy))))
            const s = pts.join(" ")
            if (size + s.length + 1 > 23000)   // (a scribble past this is kept as far as it fits)
                break
            size += s.length + 1
            out.push(s)
        }
        return out.join(";")
    }

    // The line to sign on.
    Rectangle {
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: parent.width * 0.06
        y: parent.height * 0.76
        height: Math.max(1, parent.height * 0.006)
        color: "#9aa4b5"
    }
    Text {
        textFormat: Text.PlainText
        x: parent.width * 0.06
        y: parent.height * 0.62
        text: "✕"
        color: "#9aa4b5"
        font.pixelSize: parent.height * 0.1
    }
    Canvas {
        id: canvas
        anchors.fill: parent
        onPaint: {
            const ctx = getContext("2d")
            ctx.clearRect(0, 0, width, height)
            ctx.strokeStyle = pad.ink
            ctx.lineWidth = Math.max(2, pad.height * 0.012)
            ctx.lineCap = "round"
            ctx.lineJoin = "round"
            for (const l of pad.lines) {
                if (!l.length)
                    continue
                ctx.beginPath()
                ctx.moveTo(l[0].x, l[0].y)
                for (let i = 1; i < l.length; ++i)
                    ctx.lineTo(l[i].x, l[i].y)
                if (l.length === 1)
                    ctx.lineTo(l[0].x + 0.5, l[0].y)
                ctx.stroke()
            }
        }
    }
    MouseArea {
        anchors.fill: parent
        preventStealing: true
        function at(m) { return { x: Math.max(0, Math.min(pad.width, m.x)), y: Math.max(0, Math.min(pad.height, m.y)) } }
        onPressed: m => { pad.lines = pad.lines.concat([[at(m)]]); canvas.requestPaint() }
        onPositionChanged: m => {
            const all = pad.lines.slice()
            const last = all[all.length - 1]
            const p = at(m), q = last[last.length - 1]
            if (Math.abs(p.x - q.x) + Math.abs(p.y - q.y) < 2)
                return
            all[all.length - 1] = last.concat([p])
            pad.lines = all
            canvas.requestPaint()
        }
    }
}
