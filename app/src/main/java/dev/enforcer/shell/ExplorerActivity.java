package dev.enforcer.shell;

import android.app.Activity;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.graphics.Color;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.util.Log;
import android.view.Gravity;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.ViewGroup;
import android.widget.FrameLayout;
import android.widget.TextView;

import androidx.documentfile.provider.DocumentFile;

import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.Locale;

/**
 * Renders an X-COM: Enforcer map (retail .xcm file and .utx textures from the
 * user-selected SAF folder) with OpenGL ES 3 and the same touch overlay as the
 * shell.
 *
 * Explore mode moves a fly camera. Play mode (EXTRA_PLAY=true) runs the native
 * clean-room game simulation over the same map data: walking with collision,
 * a weapon against map enemies, pickups and enemy fire. It is a native
 * reimplementation, not the original UnrealScript game logic.
 */
public final class ExplorerActivity extends Activity implements SurfaceHolder.Callback {

    private static final String TAG = "EnforcerExplorer";
    public static final String EXTRA_TREE = "enforcer_tree";
    public static final String EXTRA_MAP = "enforcer_map";
    public static final String EXTRA_PLAY = "enforcer_play";

    private boolean playMode = false;

    private SurfaceView surfaceView;
    private TextView statusView;
    private TouchLayoutStore touchStore;
    private TouchControlsOverlay overlay;
    private final Handler handler = new Handler(Looper.getMainLooper());
    private volatile boolean finished = false;
    private File gameDir;

    private final Runnable statusTick = new Runnable() {
        @Override
        public void run() {
            if (finished) {
                return;
            }
            try {
                String s = ExplorerNative.nativeStatus();
                if (s != null && !s.isEmpty()) {
                    statusView.setText(s);
                }
            } catch (Throwable ignored) {
            }
            handler.postDelayed(this, playMode ? 200 : 500);
        }
    };

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        setRequestedOrientation(ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE);
        gameDir = new File(getFilesDir(), "enforcer-game");

        final String tree = getIntent().getStringExtra(EXTRA_TREE);
        playMode = getIntent().getBooleanExtra(EXTRA_PLAY, false);
        ExplorerNative.nativeSetPlayMode(playMode);
        String map = getIntent().getStringExtra(EXTRA_MAP);
        if (map == null || map.trim().isEmpty()) {
            map = "Map00";
        }
        final String mapName = map.trim();

        FrameLayout root = new FrameLayout(this);
        surfaceView = new SurfaceView(this);
        root.addView(surfaceView, new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        touchStore = new TouchLayoutStore(this);
        InputBridge bridge = new InputBridge() {
            @Override
            public void onMove(float x, float y) {
                ExplorerNative.nativeOnMove(x, y);
            }

            @Override
            public void onLook(float dx, float dy) {
                ExplorerNative.nativeOnLook(dx, dy);
            }

            @Override
            public void onButton(String id, boolean pressed) {
                if (TouchControlsOverlay.ID_PAUSE.equals(id)) {
                    if (pressed) {
                        runOnUiThread(() -> finish());
                    }
                    return;
                }
                ExplorerNative.nativeOnButton(id, pressed);
            }
        };
        overlay = new TouchControlsOverlay(this, touchStore, bridge);
        root.addView(overlay, new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT, ViewGroup.LayoutParams.MATCH_PARENT));

        statusView = new TextView(this);
        statusView.setTextColor(Color.WHITE);
        statusView.setShadowLayer(3f, 1f, 1f, Color.BLACK);
        statusView.setTextSize(11);
        statusView.setPadding(16, 12, 16, 12);
        FrameLayout.LayoutParams sp = new FrameLayout.LayoutParams(
            ViewGroup.LayoutParams.WRAP_CONTENT, ViewGroup.LayoutParams.WRAP_CONTENT,
            Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        root.addView(statusView, sp);
        setContentView(root);

        statusView.setText(playMode ? "PLAY: preparing game data..." : "preparing game data...");
        surfaceView.getHolder().addCallback(this);

        if (tree == null || tree.isEmpty()) {
            statusView.setText("no game folder selected. Go back and pick the game folder first.");
            return;
        }

        new Thread(() -> prepareAndLoad(tree, mapName), "enforcer-explorer-prep").start();
        handler.postDelayed(statusTick, 700);
    }

    private void prepareAndLoad(String tree, String mapName) {
        try {
            List<DocumentFile> roots = new ArrayList<>();
            for (String part : tree.split("\n")) {
                String t = part.trim();
                if (t.isEmpty()) continue;
                DocumentFile r = DocumentFile.fromTreeUri(this, Uri.parse(t));
                if (r != null) roots.add(r);
            }
            if (roots.isEmpty()) {
                setStatus("game folder is not accessible");
                return;
            }
            DocumentFile maps = null;
            DocumentFile textures = null;
            for (DocumentFile root : roots) {
                if (maps == null) {
                    DocumentFile m = findNamedDir(root, "Maps", 0, 6);
                    if (m == null && hasExtension(root, ".xcm")) {
                        m = root;
                    }
                    if (m == null) {
                        m = findDirWithExtension(root, ".xcm", 0, 6);
                    }
                    if (m != null) maps = m;
                }
                if (textures == null) {
                    DocumentFile tx = findNamedDir(root, "Textures", 0, 6);
                    if (tx == null && hasExtension(root, ".utx")) {
                        tx = root;
                    }
                    if (tx == null) {
                        tx = findDirWithExtension(root, ".utx", 0, 6);
                    }
                    if (tx != null) textures = tx;
                }
            }
            File mapDir = new File(gameDir, "Maps");
            File texDir = new File(gameDir, "Textures");
            mapDir.mkdirs();
            texDir.mkdirs();

            DocumentFile mapFile = maps != null ? findFileIgnoreCase(maps, mapName + ".xcm") : null;
            if (mapFile == null || !mapFile.isFile()) {
                setStatus("map not found: Maps/" + mapName + ".xcm. Pick the folder that contains Maps, Textures, and System together.");
                return;
            }
            long mapBytes = copyIfNeeded(mapFile, new File(mapDir, mapName + ".xcm"));

            List<DocumentFile> utxFiles = new ArrayList<>();
            if (textures != null) {
                for (DocumentFile f : textures.listFiles()) {
                    String n = f.getName();
                    if (n != null && n.toLowerCase(Locale.US).endsWith(".utx")) {
                        utxFiles.add(f);
                    }
                }
            }
            int copied = 0;
            long texBytes = 0;
            for (int i = 0; i < utxFiles.size(); i++) {
                DocumentFile f = utxFiles.get(i);
                setStatus("copying textures " + (i + 1) + "/" + utxFiles.size() + ": " + f.getName());
                texBytes += copyIfNeeded(f, new File(texDir, f.getName()));
                copied++;
            }
            Log.i(TAG, "copied mapBytes=" + mapBytes + " utx=" + copied + " texBytes=" + texBytes);
            setStatus("loading map " + mapName + (playMode ? " (play mode)..." : "..."));
            File mapOnDisk = new File(mapDir, mapName + ".xcm");
            String report = ExplorerNative.nativeOpenLevel(mapOnDisk.getAbsolutePath(),
                texDir.getAbsolutePath());
            setStatus(report);
            Log.i(TAG, "openLevel: " + report);
        } catch (Throwable t) {
            Log.e(TAG, "prepare failed", t);
            setStatus("explorer error: " + t);
        }
    }

    /** Copies the document into dst unless an equal-size copy already exists. */
    private long copyIfNeeded(DocumentFile src, File dst) throws Exception {
        long len = src.length();
        if (dst.exists() && dst.length() == len && len > 0) {
            return 0;
        }
        File tmp = new File(dst.getParentFile(), dst.getName() + ".part");
        try (InputStream in = getContentResolver().openInputStream(src.getUri());
             OutputStream out = new FileOutputStream(tmp)) {
            if (in == null) {
                throw new IllegalStateException("cannot open " + src.getUri());
            }
            byte[] buf = new byte[64 * 1024];
            int n;
            while ((n = in.read(buf)) > 0) {
                out.write(buf, 0, n);
            }
            out.flush();
            if (out instanceof FileOutputStream) {
                ((FileOutputStream) out).getFD().sync();
            }
        }
        if (dst.exists()) {
            dst.delete();
        }
        if (!tmp.renameTo(dst)) {
            throw new IllegalStateException("rename failed for " + dst);
        }
        return tmp.length();
    }

    private DocumentFile findFileIgnoreCase(DocumentFile dir, String name) {
        if (dir == null || !dir.isDirectory()) {
            return null;
        }
        try {
            for (DocumentFile f : dir.listFiles()) {
                if (f != null && f.isFile() && f.getName() != null
                        && f.getName().equalsIgnoreCase(name)) {
                    return f;
                }
            }
        } catch (Throwable ignored) {
        }
        return null;
    }

    private DocumentFile findDirWithExtension(DocumentFile dir, String ext, int depth, int maxDepth) {
        if (dir == null || !dir.isDirectory()) {
            return null;
        }
        if (hasExtension(dir, ext)) {
            return dir;
        }
        if (depth >= maxDepth) {
            return null;
        }
        try {
            for (DocumentFile c : dir.listFiles()) {
                if (c != null && c.isDirectory()) {
                    DocumentFile r = findDirWithExtension(c, ext, depth + 1, maxDepth);
                    if (r != null) {
                        return r;
                    }
                }
            }
        } catch (Throwable ignored) {
        }
        return null;
    }

    private DocumentFile findNamedDir(DocumentFile dir, String name, int depth, int maxDepth) {
        if (dir == null || !dir.isDirectory()) {
            return null;
        }
        String n = dir.getName();
        if (n != null && n.equalsIgnoreCase(name)) {
            return dir;
        }
        if (depth >= maxDepth) {
            return null;
        }
        DocumentFile[] children;
        try {
            children = dir.listFiles();
        } catch (Throwable t) {
            return null;
        }
        if (children == null) {
            return null;
        }
        for (DocumentFile c : children) {
            if (c != null && c.isDirectory()) {
                DocumentFile r = findNamedDir(c, name, depth + 1, maxDepth);
                if (r != null) {
                    return r;
                }
            }
        }
        return null;
    }

    private boolean hasExtension(DocumentFile dir, String ext) {
        if (dir == null || !dir.isDirectory()) {
            return false;
        }
        try {
            for (DocumentFile f : dir.listFiles()) {
                String n = f.getName();
                if (f.isFile() && n != null && n.toLowerCase(Locale.US).endsWith(ext)) {
                    return true;
                }
            }
        } catch (Throwable ignored) {
        }
        return false;
    }

    private void setStatus(String text) {
        runOnUiThread(() -> statusView.setText(text));
    }

    @Override
    public void surfaceCreated(SurfaceHolder holder) {
        ExplorerNative.nativeSetSurface(holder.getSurface(), surfaceView.getWidth(),
            surfaceView.getHeight());
    }

    @Override
    public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
        ExplorerNative.nativeSetSurface(holder.getSurface(), width, height);
    }

    @Override
    public void surfaceDestroyed(SurfaceHolder holder) {
        ExplorerNative.nativeClearSurface();
    }

    @Override
    protected void onPause() {
        super.onPause();
        if (overlay != null) {
            overlay.setEditMode(false);
        }
    }

    @Override
    protected void onDestroy() {
        finished = true;
        handler.removeCallbacks(statusTick);
        ExplorerNative.nativeClearSurface();
        super.onDestroy();
    }

    @Override
    public void onBackPressed() {
        finish();
    }
}
