package com.studiocam.android

import android.Manifest
import android.annotation.SuppressLint
import android.app.AlertDialog
import android.content.Context
import android.content.pm.PackageManager
import android.content.res.ColorStateList
import android.graphics.Color
import android.graphics.Typeface
import android.graphics.drawable.GradientDrawable
import android.os.BatteryManager
import android.os.Bundle
import android.provider.Settings
import android.text.InputType
import android.view.*
import android.widget.*
import androidx.appcompat.app.AppCompatActivity
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import com.studiocam.android.camera.Camera2Engine
import com.studiocam.android.intercom.IntercomManager
import com.studiocam.android.network.StudioCamTransport
import com.studiocam.android.ui.FocusReticleView
import com.studiocam.android.ui.TallyFrameView
import com.studiocam.android.ui.ViewfinderGridView
import org.json.JSONObject

class MainActivity : AppCompatActivity() {
    private lateinit var transport: StudioCamTransport
    private lateinit var cameraEngine: Camera2Engine
    private lateinit var intercom: IntercomManager

    private lateinit var vfWrap: FrameLayout
    private lateinit var surfaceView: SurfaceView
    private lateinit var gridView: ViewfinderGridView
    private lateinit var focusReticle: FocusReticleView
    private lateinit var tallyFrame: TallyFrameView

    private lateinit var tallyPill: TextView
    private lateinit var hubPill: TextView
    private lateinit var statsPill: TextView
    private lateinit var micVuBar: ProgressBar
    private lateinit var zoomBadge: TextView
    private lateinit var headsetPill: TextView
    private lateinit var pauseBtn: TextView
    private lateinit var pausedBanner: TextView
    private lateinit var sceneScroll: HorizontalScrollView
    private lateinit var customSceneRow: LinearLayout
    private lateinit var scenesBtn: TextView
    private lateinit var torchBtn: TextView
    private lateinit var dimBtn: TextView
    private lateinit var proBtn: TextView
    private lateinit var dirBtn: TextView
    private lateinit var dimOverlay: FrameLayout

    private lateinit var cueBanner: LinearLayout
    private lateinit var cueText: TextView

    private lateinit var proPanel: ScrollView
    private var zoomSeekBar: SeekBar? = null
    private lateinit var directorPanel: ScrollView
    private lateinit var directorContent: LinearLayout

    private val lensButtons = mutableMapOf<String, TextView>()
    private var currentLens = "wide"
    private var surfaceReady = false
    private var lastTallyState = "standby"
    private var lastCue = ""
    private var currentHubHost = "192.168.1.98"
    private var isDimmed = false
    private var showSceneBar = true

    private fun dp(v: Int): Int = (v * resources.displayMetrics.density).toInt()
    private fun dpf(v: Float): Float = v * resources.displayMetrics.density

    private fun pillBg(fillHex: String, strokeHex: String? = null, radiusDp: Float = 20f): GradientDrawable =
        GradientDrawable().apply {
            setColor(Color.parseColor(fillHex))
            cornerRadius = dpf(radiusDp)
            if (strokeHex != null) setStroke(dp(1), Color.parseColor(strokeHex))
        }

    private fun makePillButton(
        label: String,
        fillHex: String = "#B8141822",
        textColor: Int = Color.WHITE,
        strokeHex: String? = "#38FFFFFF",
        mono: Boolean = false
    ): TextView = TextView(this).apply {
        text = label
        setTextColor(textColor)
        textSize = 12f
        typeface = if (mono) Typeface.create(Typeface.MONOSPACE, Typeface.BOLD) else Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
        gravity = Gravity.CENTER
        background = pillBg(fillHex, strokeHex)
        setPadding(dp(11), dp(6), dp(11), dp(6))
        isClickable = true
        isFocusable = true
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        hideSystemBars()

        val prefs = getSharedPreferences("studiocam", Context.MODE_PRIVATE)
        currentHubHost = prefs.getString("hub_host", "192.168.1.98") ?: "192.168.1.98"

        val devId = Settings.Secure.getString(contentResolver, Settings.Secure.ANDROID_ID) ?: "android-cam"
        transport = StudioCamTransport(devId)
        cameraEngine = Camera2Engine(this)
        intercom = IntercomManager(this)

        val root = FrameLayout(this).apply { setBackgroundColor(Color.BLACK) }

        // 16:9 centered viewfinder container (1080p Full HD, pinch-to-zoom + tap-to-autofocus enabled)
        vfWrap = FrameLayout(this).apply { setBackgroundColor(Color.BLACK) }
        surfaceView = SurfaceView(this)
        surfaceView.holder.setFixedSize(1920, 1080)
        vfWrap.addView(surfaceView, FrameLayout.LayoutParams(-1, -1))

        gridView = ViewfinderGridView(this).apply { visibility = View.GONE }
        vfWrap.addView(gridView, FrameLayout.LayoutParams(-1, -1))

        focusReticle = FocusReticleView(this)
        vfWrap.addView(focusReticle, FrameLayout.LayoutParams(-1, -1))

        root.addView(vfWrap, FrameLayout.LayoutParams(-1, -1, Gravity.CENTER))

        vfWrap.post {
            val w = root.width
            val h = root.height
            if (w > 0 && h > 0) {
                val targetW = minOf(w, (h * 16f / 9f).toInt())
                val targetH = (targetW * 9f / 16f).toInt()
                vfWrap.layoutParams = FrameLayout.LayoutParams(targetW, targetH, Gravity.CENTER)
            }
        }

        setupViewfinderGestures()

        tallyFrame = TallyFrameView(this)
        root.addView(tallyFrame, FrameLayout.LayoutParams(-1, -1))

        // Floating Zoom badge
        zoomBadge = makePillButton("1.0x", "#B8000000", Color.parseColor("#FACC15"), "#66FACC15", mono = true).apply {
            visibility = View.GONE
        }
        root.addView(zoomBadge, FrameLayout.LayoutParams(-2, -2, Gravity.BOTTOM or Gravity.CENTER_HORIZONTAL).apply {
            bottomMargin = dp(64)
        })

        // --- TOP BROADCAST BAR (DroidCam clean minimal style) ---
        val topBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(14), dp(12), dp(14), dp(8))
        }

        tallyPill = makePillButton("STANDBY", "#CC242936", Color.WHITE, "#556075")
        hubPill = makePillButton("HUB: $currentHubHost", "#CC141822", Color.parseColor("#F59E0B"), "#F59E0B", mono = true).apply {
            setOnClickListener { showHubDialog() }
        }
        statsPill = makePillButton("1080p • --fps • ${readBatteryPct()}%", "#B310131A", Color.parseColor("#CBD5E1"), "#334155", mono = true)

        micVuBar = ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal).apply {
            max = 100
            progress = 0
            progressTintList = ColorStateList.valueOf(Color.parseColor("#10B981"))
            progressBackgroundTintList = ColorStateList.valueOf(Color.parseColor("#334155"))
            layoutParams = LinearLayout.LayoutParams(dp(44), dp(8))
        }

        headsetPill = makePillButton("MUTED", "#E6F59E0B", Color.BLACK, null).apply {
            setOnClickListener {
                intercom.allowSpeakerOverride = !intercom.allowSpeakerOverride
                refreshHeadsetBadge(intercom.headsetConnected)
            }
        }
        scenesBtn = makePillButton("SCENES", "#CC1E293B", Color.parseColor("#38BDF8"), "#38BDF8").apply {
            setOnClickListener {
                showSceneBar = !showSceneBar
                sceneScroll.visibility = if (showSceneBar && customSceneRow.childCount > 0) View.VISIBLE else View.GONE
                setTextColor(if (showSceneBar) Color.parseColor("#38BDF8") else Color.parseColor("#94A3B8"))
            }
        }
        dimBtn = makePillButton("DIM", "#CC141822", Color.WHITE, "#38FFFFFF").apply {
            setOnClickListener { toggleDimMode(true) }
        }
        proBtn = makePillButton("PRO", "#CC141822", Color.WHITE, "#38FFFFFF").apply {
            setOnClickListener {
                directorPanel.visibility = View.GONE
                proPanel.visibility = if (proPanel.visibility == View.VISIBLE) View.GONE else View.VISIBLE
            }
        }
        dirBtn = makePillButton("DIR", "#CC141822", Color.WHITE, "#38FFFFFF").apply {
            setOnClickListener {
                proPanel.visibility = View.GONE
                directorPanel.visibility = if (directorPanel.visibility == View.VISIBLE) View.GONE else View.VISIBLE
            }
        }

        topBar.addView(tallyPill)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        topBar.addView(hubPill)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        topBar.addView(statsPill)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        topBar.addView(micVuBar)
        topBar.addView(Space(this), LinearLayout.LayoutParams(0, 1, 1f))
        topBar.addView(headsetPill)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        topBar.addView(scenesBtn)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        topBar.addView(dimBtn)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        topBar.addView(proBtn)
        topBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        topBar.addView(dirBtn)
        root.addView(topBar, FrameLayout.LayoutParams(-1, -2, Gravity.TOP))

        // --- DIRECTOR CUE BANNER ---
        cueBanner = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            background = pillBg("#FACC15", "#CA8A04", 14f)
            setPadding(dp(14), dp(8), dp(14), dp(8))
            visibility = View.GONE
        }
        cueText = TextView(this).apply {
            setTextColor(Color.BLACK)
            typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
            textSize = 14f
        }
        val ackBtn = makePillButton("COPY", "#111827", Color.WHITE, null).apply {
            setOnClickListener {
                transport.sendCueAck(lastCue)
                cueBanner.visibility = View.GONE
            }
        }
        cueBanner.addView(cueText)
        cueBanner.addView(Space(this), LinearLayout.LayoutParams(dp(10), 1))
        cueBanner.addView(ackBtn)
        root.addView(cueBanner, FrameLayout.LayoutParams(-2, -2, Gravity.TOP or Gravity.CENTER_HORIZONTAL).apply {
            topMargin = dp(56)
        })

        // --- PAUSED BANNER (shows when camera source is deactivated in OBS) ---
        pausedBanner = makePillButton("⏸ PAUSED — OBS SOURCE DEACTIVATED (TAP PLAY TO RESUME)", "#D9F59E0B", Color.BLACK, "#FACC15", mono = false).apply {
            visibility = View.GONE
            setOnClickListener { togglePauseVideo() }
        }
        root.addView(pausedBanner, FrameLayout.LayoutParams(-2, -2, Gravity.CENTER))

        // --- CUSTOM SCENE QUICK BAR (configured inside OBS Dock) ---
        sceneScroll = HorizontalScrollView(this).apply {
            isHorizontalScrollBarEnabled = false
            visibility = View.GONE
        }
        customSceneRow = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(14), dp(4), dp(14), dp(4))
        }
        sceneScroll.addView(customSceneRow)
        root.addView(sceneScroll, FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM).apply {
            bottomMargin = dp(56)
        })

        // --- BOTTOM CONTROL DOCK ---
        val bottomBar = LinearLayout(this).apply {
            orientation = LinearLayout.HORIZONTAL
            gravity = Gravity.CENTER_VERTICAL
            setPadding(dp(14), dp(8), dp(14), dp(14))
        }

        listOf("0.5x" to "ultra_wide", "1x" to "wide", "2x" to "telephoto", "Front" to "front").forEach { (label, lens) ->
            val btn = makePillButton(
                label,
                if (lens == currentLens) "#FACC15" else "#B8141822",
                if (lens == currentLens) Color.BLACK else Color.WHITE,
                "#38FFFFFF"
            ).apply {
                setOnClickListener { selectLens(lens) }
            }
            lensButtons[lens] = btn
            bottomBar.addView(btn)
            bottomBar.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        }

        torchBtn = makePillButton("TORCH", "#B8141822", Color.WHITE, "#38FFFFFF").apply {
            setOnClickListener {
                val on = cameraEngine.toggleTorch()
                background = pillBg(if (on) "#FACC15" else "#B8141822", "#38FFFFFF")
                setTextColor(if (on) Color.BLACK else Color.WHITE)
            }
        }
        bottomBar.addView(torchBtn)

        bottomBar.addView(Space(this), LinearLayout.LayoutParams(0, 1, 1f))

        pauseBtn = makePillButton("PAUSE", "#CC334155", Color.WHITE, "#64748B").apply {
            setOnClickListener { togglePauseVideo() }
        }
        bottomBar.addView(pauseBtn)
        bottomBar.addView(Space(this), LinearLayout.LayoutParams(dp(8), 1))

        val copyQuickBtn = makePillButton("COPY", "#CC1D4ED8", Color.WHITE, "#60A5FA").apply {
            setOnClickListener {
                transport.sendCueAck(lastCue.ifEmpty { "READY" })
                cueBanner.visibility = View.GONE
                Toast.makeText(this@MainActivity, "Sent COPY ack", Toast.LENGTH_SHORT).show()
            }
        }
        bottomBar.addView(copyQuickBtn)
        bottomBar.addView(Space(this), LinearLayout.LayoutParams(dp(8), 1))

        val pttBtn = makePillButton("HOLD PTT", "#E6D97706", Color.WHITE, "#FBBF24").apply {
            setPadding(dp(16), dp(9), dp(16), dp(9))
            setOnTouchListener { v, ev ->
                when (ev.action) {
                    MotionEvent.ACTION_DOWN -> {
                        intercom.setPttActive(true)
                        (v as TextView).text = "TALKING..."
                        v.background = pillBg("#FF1E2D", "#FCA5A5")
                    }
                    MotionEvent.ACTION_UP, MotionEvent.ACTION_CANCEL -> {
                        intercom.setPttActive(false)
                        (v as TextView).text = "HOLD PTT"
                        v.background = pillBg("#E6D97706", "#FBBF24")
                    }
                }
                true
            }
        }
        bottomBar.addView(pttBtn)
        root.addView(bottomBar, FrameLayout.LayoutParams(-1, -2, Gravity.BOTTOM))

        // --- PRO MANUAL CONTROLS DRAWER ---
        proPanel = buildProDrawer()
        root.addView(proPanel, FrameLayout.LayoutParams(dp(290), -1, Gravity.END).apply {
            topMargin = dp(52)
            bottomMargin = dp(58)
            rightMargin = dp(12)
        })

        // --- IN-APP DIRECTOR MANAGER DRAWER ---
        directorPanel = ScrollView(this).apply {
            background = pillBg("#EC11151E", "#334155", 16f)
            setPadding(dp(14), dp(14), dp(14), dp(14))
            visibility = View.GONE
        }
        directorContent = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        directorContent.addView(makeSectionTitle("IN-APP DIRECTOR CONSOLE"))
        directorContent.addView(makeSubtitle("Connect OBS Hub ($currentHubHost:47471) to manage scenes & cameras."))
        directorPanel.addView(directorContent)
        root.addView(directorPanel, FrameLayout.LayoutParams(dp(340), -1, Gravity.END).apply {
            topMargin = dp(52)
            bottomMargin = dp(58)
            rightMargin = dp(12)
        })

        // --- BATTERY-SAVER DIM OVERLAY (DroidCam style) ---
        dimOverlay = FrameLayout(this).apply {
            setBackgroundColor(Color.parseColor("#EE000000"))
            visibility = View.GONE
            setOnClickListener { toggleDimMode(false) }
        }
        dimOverlay.addView(TextView(this).apply {
            text = "POWER SAVE DIM MODE\nStreaming continues • Tap screen to wake"
            setTextColor(Color.parseColor("#64748B"))
            gravity = Gravity.CENTER
            textSize = 14f
            typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
        }, FrameLayout.LayoutParams(-2, -2, Gravity.CENTER))
        root.addView(dimOverlay, FrameLayout.LayoutParams(-1, -1))

        setContentView(root)
        wireCallbacks()
        ensurePermissions()
    }

    @SuppressLint("ClickableViewAccessibility")
    private fun setupViewfinderGestures() {
        val scaleDetector = ScaleGestureDetector(this, object : ScaleGestureDetector.SimpleOnScaleGestureListener() {
            override fun onScale(detector: ScaleGestureDetector): Boolean {
                val nextZoom = cameraEngine.setZoom(cameraEngine.zoomRatio * detector.scaleFactor)
                showZoomBadge(nextZoom)
                zoomSeekBar?.progress = ((nextZoom - 1.0f) * 10f).toInt().coerceIn(0, 50)
                return true
            }
        })

        val tapDetector = GestureDetector(this, object : GestureDetector.SimpleOnGestureListener() {
            override fun onSingleTapUp(e: MotionEvent): Boolean {
                // Close open drawers on tap, otherwise trigger Tap-to-Autofocus like normal camera!
                if (proPanel.visibility == View.VISIBLE || directorPanel.visibility == View.VISIBLE) {
                    proPanel.visibility = View.GONE
                    directorPanel.visibility = View.GONE
                    return true
                }
                val w = vfWrap.width.toFloat().coerceAtLeast(1f)
                val h = vfWrap.height.toFloat().coerceAtLeast(1f)
                focusReticle.showTap(e.x, e.y)
                cameraEngine.triggerTapToFocus(e.x / w, e.y / h)
                return true
            }

            override fun onDoubleTap(e: MotionEvent): Boolean {
                val z = cameraEngine.setZoom(1.0f)
                showZoomBadge(z)
                zoomSeekBar?.progress = 0
                return true
            }
        })

        vfWrap.setOnTouchListener { _, event ->
            scaleDetector.onTouchEvent(event)
            if (!scaleDetector.isInProgress) {
                tapDetector.onTouchEvent(event)
            }
            true
        }
    }

    private val hideZoomRunnable = Runnable { zoomBadge.visibility = View.GONE }
    private fun showZoomBadge(zoom: Float) {
        zoomBadge.removeCallbacks(hideZoomRunnable)
        zoomBadge.text = "${"%.1f".format(zoom)}x"
        zoomBadge.visibility = View.VISIBLE
        zoomBadge.postDelayed(hideZoomRunnable, 1400L)
    }

    private fun togglePauseVideo() {
        val nextPaused = !cameraEngine.videoPaused
        cameraEngine.setVideoPaused(nextPaused)
        pausedBanner.visibility = if (nextPaused) View.VISIBLE else View.GONE
        if (nextPaused) {
            pauseBtn.text = "▶ PLAY"
            pauseBtn.background = pillBg("#E610B981", "#6EE7B7")
            pauseBtn.setTextColor(Color.BLACK)
        } else {
            pauseBtn.text = "PAUSE"
            pauseBtn.background = pillBg("#CC334155", "#64748B")
            pauseBtn.setTextColor(Color.WHITE)
        }
        transport.sendTelemetry(readBatteryPct(), intercom.headsetConnected, "ifb_one_way", nextPaused)
    }

    private fun toggleDimMode(dim: Boolean) {
        isDimmed = dim
        dimOverlay.visibility = if (dim) View.VISIBLE else View.GONE
        val lp = window.attributes
        lp.screenBrightness = if (dim) 0.02f else WindowManager.LayoutParams.BRIGHTNESS_OVERRIDE_NONE
        window.attributes = lp
    }

    private fun buildProDrawer(): ScrollView {
        val scroll = ScrollView(this).apply {
            background = pillBg("#EC11151E", "#334155", 16f)
            setPadding(dp(14), dp(14), dp(14), dp(14))
            visibility = View.GONE
        }
        val box = LinearLayout(this).apply { orientation = LinearLayout.VERTICAL }
        box.addView(makeSectionTitle("PRO CAMERA CONTROLS"))

        val resRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val btn1080 = makePillButton("1080p FHD", "#FACC15", Color.BLACK, "#38FFFFFF")
        val btn720 = makePillButton("720p HD", "#B8141822", Color.WHITE, "#38FFFFFF")
        btn1080.setOnClickListener {
            surfaceView.holder.setFixedSize(1920, 1080)
            cameraEngine.setResolution(1920, 1080)
            btn1080.background = pillBg("#FACC15", "#38FFFFFF"); btn1080.setTextColor(Color.BLACK)
            btn720.background = pillBg("#B8141822", "#38FFFFFF"); btn720.setTextColor(Color.WHITE)
        }
        btn720.setOnClickListener {
            surfaceView.holder.setFixedSize(1280, 720)
            cameraEngine.setResolution(1280, 720)
            btn720.background = pillBg("#FACC15", "#38FFFFFF"); btn720.setTextColor(Color.BLACK)
            btn1080.background = pillBg("#B8141822", "#38FFFFFF"); btn1080.setTextColor(Color.WHITE)
        }
        resRow.addView(btn1080)
        resRow.addView(Space(this), LinearLayout.LayoutParams(dp(8), 1))
        resRow.addView(btn720)
        box.addView(resRow)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(8)))

        val codecFpsRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
        val btn30 = makePillButton("30 FPS", "#FACC15", Color.BLACK, "#38FFFFFF")
        val btn60 = makePillButton("60 FPS", "#B8141822", Color.WHITE, "#38FFFFFF")
        val btnH264 = makePillButton("H.264", "#FACC15", Color.BLACK, "#38FFFFFF")
        val btnHevc = makePillButton("HEVC", "#B8141822", Color.WHITE, "#38FFFFFF")
        fun stylePair(active: TextView, inactive: TextView) {
            active.background = pillBg("#FACC15", "#38FFFFFF"); active.setTextColor(Color.BLACK)
            inactive.background = pillBg("#B8141822", "#38FFFFFF"); inactive.setTextColor(Color.WHITE)
        }
        btn30.setOnClickListener {
            cameraEngine.setCodecAndFps(cameraEngine.useHevc, 30)
            stylePair(btn30, btn60)
        }
        btn60.setOnClickListener {
            cameraEngine.setCodecAndFps(cameraEngine.useHevc, 60)
            stylePair(btn60, btn30)
        }
        btnH264.setOnClickListener {
            cameraEngine.setCodecAndFps(false, cameraEngine.currentFps)
            stylePair(btnH264, btnHevc)
        }
        btnHevc.setOnClickListener {
            cameraEngine.setCodecAndFps(true, cameraEngine.currentFps)
            stylePair(btnHevc, btnH264)
        }
        codecFpsRow.addView(btn30)
        codecFpsRow.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        codecFpsRow.addView(btn60)
        codecFpsRow.addView(Space(this), LinearLayout.LayoutParams(dp(12), 1))
        codecFpsRow.addView(btnH264)
        codecFpsRow.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        codecFpsRow.addView(btnHevc)
        box.addView(codecFpsRow)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(8)))

        val autoDiscoverBtn = makePillButton("Auto-Discover OBS PC (UDP)", "#1E3A8A", Color.WHITE, "#60A5FA").apply {
            setOnClickListener {
                transport.discoverHub()
                Toast.makeText(this@MainActivity, "Scanning LAN for OBS StudioCam Hub...", Toast.LENGTH_SHORT).show()
            }
        }
        box.addView(autoDiscoverBtn)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(8)))

        val camMicToggle = CheckBox(this).apply {
            text = "Stream Phone Mic Audio to OBS"
            setTextColor(Color.WHITE)
            isChecked = true
            setOnCheckedChangeListener { _, checked ->
                cameraEngine.camAudioEnabled = checked
            }
        }
        box.addView(camMicToggle)

        val gridToggle = CheckBox(this).apply {
            text = "Show Rule-of-Thirds Grid"
            setTextColor(Color.WHITE)
            isChecked = false
            setOnCheckedChangeListener { _, checked ->
                gridView.visibility = if (checked) View.VISIBLE else View.GONE
            }
        }
        box.addView(gridToggle)
        box.addView(Space(this), LinearLayout.LayoutParams(1, dp(8)))

        fun addSlider(title: String, minVal: Int, maxVal: Int, initVal: Int, unit: String, onSet: (Int, TextView) -> Unit): SeekBar {
            val lbl = TextView(this).apply {
                text = "$title: $initVal$unit"
                setTextColor(Color.parseColor("#E2E8F0"))
                textSize = 12f
                typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
            }
            val bar = SeekBar(this).apply {
                max = maxVal - minVal
                progress = initVal - minVal
                setOnSeekBarChangeListener(object : SeekBar.OnSeekBarChangeListener {
                    override fun onProgressChanged(sb: SeekBar?, p: Int, fromUser: Boolean) {
                        val v = minVal + p
                        lbl.text = "$title: $v$unit"
                        if (fromUser) onSet(v, lbl)
                    }
                    override fun onStartTrackingTouch(sb: SeekBar?) {}
                    override fun onStopTrackingTouch(sb: SeekBar?) {}
                })
            }
            box.addView(lbl)
            box.addView(bar)
            box.addView(Space(this), LinearLayout.LayoutParams(1, dp(8)))
            return bar
        }

        addSlider("ISO", 100, 3200, 400, "") { iso, _ ->
            cameraEngine.applyRemoteCommand(JSONObject().put("iso", iso))
        }
        addSlider("WB Kelvin", 2800, 7500, 4800, "K") { k, _ ->
            cameraEngine.applyRemoteCommand(JSONObject().put("wbKelvin", k))
        }
        addSlider("Manual Focus", 0, 100, 50, "%") { pct, _ ->
            cameraEngine.applyRemoteCommand(JSONObject().put("focusDist", pct / 100.0))
        }
        zoomSeekBar = addSlider("Zoom", 10, 60, 10, "x") { z10, lbl ->
            val z = z10 / 10.0f
            lbl.text = "Zoom: ${"%.1f".format(z)}x"
            cameraEngine.setZoom(z)
        }

        val autoBtn = makePillButton("Reset to Auto AE / AF / AWB", "#CC1D4ED8", Color.WHITE, "#60A5FA").apply {
            setOnClickListener {
                cameraEngine.resetToAuto()
                zoomSeekBar?.progress = 0
                showZoomBadge(1.0f)
            }
        }
        box.addView(autoBtn)
        scroll.addView(box)
        return scroll
    }

    private fun makeSectionTitle(txt: String): TextView = TextView(this).apply {
        text = txt
        setTextColor(Color.parseColor("#FACC15"))
        textSize = 13f
        typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
        setPadding(0, 0, 0, dp(8))
    }

    private fun makeSubtitle(txt: String): TextView = TextView(this).apply {
        text = txt
        setTextColor(Color.parseColor("#94A3B8"))
        textSize = 12f
        typeface = Typeface.SANS_SERIF
    }

    private fun selectLens(lens: String) {
        currentLens = lens
        cameraEngine.openLens(lens)
        zoomSeekBar?.progress = 0
        lensButtons.forEach { (k, btn) ->
            val active = (k == lens)
            btn.background = pillBg(if (active) "#FACC15" else "#B8141822", "#38FFFFFF")
            btn.setTextColor(if (active) Color.BLACK else Color.WHITE)
        }
    }

    private fun refreshHeadsetBadge(hasEar: Boolean) {
        runOnUiThread {
            if (hasEar) {
                headsetPill.text = "EAR READY"
                headsetPill.background = pillBg("#E610B981", null)
                headsetPill.setTextColor(Color.BLACK)
            } else if (intercom.allowSpeakerOverride) {
                headsetPill.text = "SPEAKER ON"
                headsetPill.background = pillBg("#E6EF4444", null)
                headsetPill.setTextColor(Color.WHITE)
            } else {
                headsetPill.text = "MUTED"
                headsetPill.background = pillBg("#E6F59E0B", null)
                headsetPill.setTextColor(Color.BLACK)
            }
        }
    }

    private fun showHubDialog() {
        val input = EditText(this).apply {
            setText(currentHubHost)
            inputType = InputType.TYPE_CLASS_TEXT
            typeface = Typeface.MONOSPACE
            setPadding(dp(16), dp(12), dp(16), dp(12))
        }
        AlertDialog.Builder(this)
            .setTitle("OBS Studio Hub IP")
            .setMessage("Enter your OBS PC Wi-Fi IP (PC IP: 192.168.1.98) or 127.0.0.1 over ADB:")
            .setView(input)
            .setPositiveButton("Connect") { _, _ ->
                val ip = input.text.toString().trim()
                if (ip.isNotEmpty()) {
                    currentHubHost = ip
                    getSharedPreferences("studiocam", Context.MODE_PRIVATE).edit().putString("hub_host", ip).apply()
                    hubPill.text = "HUB: $ip"
                    transport.reconnectHub(ip)
                }
            }
            .setNeutralButton("Auto-Discover") { _, _ ->
                transport.discoverHub()
                Toast.makeText(this, "Scanning LAN for OBS PC...", Toast.LENGTH_SHORT).show()
            }
            .setNegativeButton("Cancel", null)
            .show()
    }

    private fun readBatteryPct(): Int {
        val bm = getSystemService(Context.BATTERY_SERVICE) as? BatteryManager
        return bm?.getIntProperty(BatteryManager.BATTERY_PROPERTY_CAPACITY)?.coerceIn(0, 100) ?: 100
    }

    private fun wireCallbacks() {
        cameraEngine.onEncodedNAL = { nal, isKey, isHevc, pts ->
            transport.sendVideoNAL(nal, isKey, isHevc, pts)
        }
        cameraEngine.onCamAudioPcm = { pcm, pts ->
            transport.sendCamAudioPcm(pcm, pts)
        }
        cameraEngine.onMicLevel = { lvl ->
            runOnUiThread {
                val pct = (lvl * 100f).toInt().coerceIn(0, 100)
                micVuBar.progress = pct
                val tint = when {
                    pct > 85 -> "#EF4444"
                    pct > 55 -> "#FACC15"
                    else -> "#10B981"
                }
                micVuBar.progressTintList = ColorStateList.valueOf(Color.parseColor(tint))
            }
        }
        transport.onHubDiscovered = { ip, hostName ->
            runOnUiThread {
                if (!transport.isHubConnected && ip != currentHubHost && !ip.startsWith("127.")) {
                    currentHubHost = ip
                    getSharedPreferences("studiocam", Context.MODE_PRIVATE).edit().putString("hub_host", ip).apply()
                    hubPill.text = "HUB: $hostName ($ip)"
                }
            }
        }
        intercom.onTransmitPacket = { pcm ->
            transport.sendIntercomPcm(pcm, targetCamId = 0, isDirector = false)
        }
        cameraEngine.onFaceMeta = { x, y, w, h, conf, pts ->
            transport.sendFaceMeta(x, y, w, h, conf, pts)
        }
        cameraEngine.onStats = { fps, kbps ->
            runOnUiThread {
                statsPill.text = "${cameraEngine.currentHeight}p • ${fps}fps • ${kbps}k • ${readBatteryPct()}%"
            }
        }
        transport.onMediaClientConnected = { cameraEngine.requestSyncFrame() }
        transport.onConnectionStateChanged = { hubOk, mediaOk ->
            runOnUiThread {
                val label = when {
                    hubOk && mediaOk -> "OBS LIVE"
                    hubOk -> "HUB OK"
                    else -> "HUB: $currentHubHost"
                }
                val col = if (hubOk) "#10B981" else "#F59E0B"
                hubPill.text = label
                hubPill.setTextColor(Color.parseColor(col))
                hubPill.background = pillBg("#CC141822", col)
            }
        }
        intercom.onHeadsetChanged = { hasEar ->
            refreshHeadsetBadge(hasEar)
            transport.sendTelemetry(readBatteryPct(), hasEar, "ifb_one_way", cameraEngine.videoPaused)
        }
        transport.onTallyChanged = { state, pgm, pvw, onAir ->
            runOnUiThread {
                tallyFrame.tallyState = state
                when (state) {
                    "program" -> {
                        val air = if (onAir) "ON AIR" else "LIVE"
                        tallyPill.text = "● $air • $pgm"
                        tallyPill.background = pillBg("#FF1E2D", "#FCA5A5")
                        tallyPill.setTextColor(Color.WHITE)
                    }
                    "preview" -> {
                        tallyPill.text = "◐ PREVIEW • $pvw"
                        tallyPill.background = pillBg("#00E676", "#86EFAC")
                        tallyPill.setTextColor(Color.BLACK)
                    }
                    else -> {
                        tallyPill.text = "STANDBY"
                        tallyPill.background = pillBg("#CC242936", "#556075")
                        tallyPill.setTextColor(Color.WHITE)
                    }
                }
                if (lastTallyState != "program" && state == "program") {
                    intercom.triggerTallyHaptic(true)
                }
                lastTallyState = state
            }
        }
        transport.onDirectorCue = { from, cue, _ ->
            if (cue.isNotEmpty()) {
                lastCue = cue
                runOnUiThread {
                    cueText.text = "$from: $cue"
                    cueBanner.visibility = View.VISIBLE
                    intercom.triggerTallyHaptic(false)
                }
            }
        }
        transport.onRemoteCamSet = { cmd -> cameraEngine.applyRemoteCommand(cmd) }
        transport.onIntercomPacket = { pkt -> intercom.receiveIntercomPacket(pkt) }
        transport.onRosterSync = { roster ->
            runOnUiThread {
                rebuildCustomSceneBar(roster)
                rebuildDirectorRoster(roster)
            }
        }

        surfaceView.holder.addCallback(object : SurfaceHolder.Callback {
            override fun surfaceCreated(holder: SurfaceHolder) {
                surfaceReady = true
                if (hasPermissions()) cameraEngine.start(holder.surface)
            }
            override fun surfaceChanged(holder: SurfaceHolder, format: Int, w: Int, h: Int) {}
            override fun surfaceDestroyed(holder: SurfaceHolder) {
                surfaceReady = false
                cameraEngine.stop()
            }
        })

        intercom.start()
        transport.start(currentHubHost)
    }

    private fun rebuildCustomSceneBar(roster: JSONObject) {
        customSceneRow.removeAllViews()
        if (!roster.optBoolean("allowMobileSceneSwitch", true)) {
            sceneScroll.visibility = View.GONE
            return
        }
        val custom = roster.optJSONArray("customScenes")
        val fallback = roster.optJSONArray("scenes")
        val count = custom?.length() ?: 0
        val useFallback = (count == 0 && fallback != null && fallback.length() > 0)
        if (count == 0 && !useFallback) {
            sceneScroll.visibility = View.GONE
            return
        }

        sceneScroll.visibility = if (showSceneBar) View.VISIBLE else View.GONE
        customSceneRow.addView(TextView(this).apply {
            text = "SCENE"
            setTextColor(Color.parseColor("#94A3B8"))
            textSize = 10f
            typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
            setPadding(0, 0, dp(8), 0)
        })

        val pgm = roster.optString("programScene", "")
        val pvw = roster.optString("previewScene", "")
        val studio = roster.optBoolean("studioMode", false)

        val total = if (useFallback) fallback!!.length() else count
        for (i in 0 until total) {
            val scene: String
            val label: String
            if (useFallback) {
                scene = fallback!!.getString(i)
                label = scene
            } else {
                val item = custom!!.getJSONObject(i)
                scene = item.optString("scene")
                label = item.optString("label", scene)
            }
            val isLive = (scene == pgm)
            val isPvw = (studio && scene == pvw && !isLive)

            val fill = when {
                isLive -> "#E6FF1E2D"
                isPvw -> "#E600E676"
                else -> "#CC141822"
            }
            val fg = if (isPvw) Color.BLACK else Color.WHITE
            val stroke = when {
                isLive -> "#FCA5A5"
                isPvw -> "#86EFAC"
                else -> "#475569"
            }
            val tag = when {
                isLive -> "● $label"
                isPvw -> "◐ $label"
                else -> label
            }
            customSceneRow.addView(makePillButton(tag, fill, fg, stroke).apply {
                setOnClickListener { transport.sendCustomSceneSwitch(scene) }
            })
            customSceneRow.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
        }
    }

    private fun rebuildDirectorRoster(roster: JSONObject) {
        directorContent.removeAllViews()
        directorContent.addView(makeSectionTitle("IN-APP DIRECTOR CONSOLE"))

        val pgm = roster.optString("programScene", "")
        val pvw = roster.optString("previewScene", "")
        val studio = roster.optBoolean("studioMode", false)
        directorContent.addView(makeSubtitle("PGM: $pgm" + if (studio) "  |  PVW: $pvw" else ""))
        directorContent.addView(Space(this), LinearLayout.LayoutParams(1, dp(8)))

        val scenes = roster.optJSONArray("scenes")
        if (scenes != null && scenes.length() > 0) {
            val row = HorizontalScrollView(this)
            val inner = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
            for (i in 0 until scenes.length()) {
                val sc = scenes.getString(i)
                val active = (sc == pgm)
                inner.addView(makePillButton(sc, if (active) "#FF1E2D" else "#1E293B", Color.WHITE, "#475569").apply {
                    setOnClickListener {
                        transport.sendObsCommand(if (studio) "set_preview_scene" else "set_program_scene", sc)
                    }
                })
                inner.addView(Space(this), LinearLayout.LayoutParams(dp(6), 1))
            }
            if (studio) {
                inner.addView(makePillButton("CUT", "#D97706", Color.WHITE, null).apply {
                    setOnClickListener { transport.sendObsCommand("transition") }
                })
            }
            row.addView(inner)
            directorContent.addView(row)
            directorContent.addView(Space(this), LinearLayout.LayoutParams(1, dp(10)))
        }

        val cams = roster.optJSONArray("cameras") ?: return
        for (i in 0 until cams.length()) {
            val c = cams.getJSONObject(i)
            val devId = c.optString("deviceId")
            val name = c.optString("name")
            val tally = c.optString("tally", "standby")
            val stroke = when (tally) {
                "program" -> "#FF1E2D"
                "preview" -> "#00E676"
                else -> "#334155"
            }

            val card = LinearLayout(this).apply {
                orientation = LinearLayout.VERTICAL
                background = pillBg("#1A202C", stroke, 12f)
                setPadding(dp(10), dp(10), dp(10), dp(10))
            }
            val head = TextView(this).apply {
                text = "#${c.optInt("camId")} $name  [${tally.uppercase()}]"
                setTextColor(Color.WHITE)
                typeface = Typeface.create(Typeface.SANS_SERIF, Typeface.BOLD)
                textSize = 13f
            }
            card.addView(head)
            card.addView(Space(this), LinearLayout.LayoutParams(1, dp(6)))

            val cueRow = LinearLayout(this).apply { orientation = LinearLayout.HORIZONTAL }
            listOf("ZOOM IN", "WIDER", "HOLD", "FOCUS").forEach { cue ->
                cueRow.addView(makePillButton(cue, "#263142", Color.WHITE, "#475569", mono = true).apply {
                    textSize = 10f
                    setPadding(dp(8), dp(5), dp(8), dp(5))
                    setOnClickListener { transport.sendDirectorCue(devId, cue) }
                })
                cueRow.addView(Space(this), LinearLayout.LayoutParams(dp(4), 1))
            }
            card.addView(cueRow)
            directorContent.addView(card)
            directorContent.addView(Space(this), LinearLayout.LayoutParams(1, dp(8)))
        }
    }

    override fun onKeyDown(keyCode: Int, event: KeyEvent?): Boolean {
        if (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN) {
            if (event?.repeatCount == 0) intercom.setPttActive(true)
            return true
        }
        return super.onKeyDown(keyCode, event)
    }

    override fun onKeyUp(keyCode: Int, event: KeyEvent?): Boolean {
        if (keyCode == KeyEvent.KEYCODE_VOLUME_DOWN) {
            intercom.setPttActive(false)
            return true
        }
        return super.onKeyUp(keyCode, event)
    }

    override fun onResume() {
        super.onResume()
        hideSystemBars()
        if (surfaceReady && hasPermissions() && surfaceView.holder.surface.isValid) {
            cameraEngine.start(surfaceView.holder.surface)
        }
    }

    override fun onRequestPermissionsResult(requestCode: Int, permissions: Array<out String>, grantResults: IntArray) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == 100 && surfaceReady && hasPermissions() && surfaceView.holder.surface.isValid) {
            cameraEngine.start(surfaceView.holder.surface)
        }
    }

    private fun hideSystemBars() {
        @Suppress("DEPRECATION")
        window.decorView.systemUiVisibility = (
            View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY or
                View.SYSTEM_UI_FLAG_FULLSCREEN or
                View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
            )
    }

    private fun hasPermissions(): Boolean =
        ContextCompat.checkSelfPermission(this, Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED &&
            ContextCompat.checkSelfPermission(this, Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED

    private fun ensurePermissions() {
        if (!hasPermissions()) {
            ActivityCompat.requestPermissions(
                this,
                arrayOf(Manifest.permission.CAMERA, Manifest.permission.RECORD_AUDIO),
                100
            )
        }
    }

    override fun onDestroy() {
        super.onDestroy()
        cameraEngine.stop()
        intercom.stop()
        transport.stop()
    }
}
