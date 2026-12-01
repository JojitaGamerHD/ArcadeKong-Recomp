package io.github.jojitagamerhd.arcadekong;

import android.content.ActivityNotFoundException;
import android.content.Context;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.util.Log;
import android.view.Display;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.Surface;
import android.view.SurfaceHolder;
import android.widget.Toast;
import org.libsdl.app.SDLActivity;
import org.libsdl.app.SDLSurface;

import java.io.ByteArrayInputStream;
import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.StandardCopyOption;
import java.security.MessageDigest;
import java.security.NoSuchAlgorithmException;

public final class ArcadeActivity extends SDLActivity {
    private static final String TAG = "ArcadeKong";
    private static final int ROM_REQUEST = 101;
    private static final int ROM_SIZE = 24592;
    private static final String ROM_HASH =
        "aa408f5a6b97c0d738e7e8b489a5617ad4a9ecdee2b05c4ee504210ce31b2825";
    private volatile int requestedFrameRate = 60;

    @Override
    protected String[] getLibraries() {
        return new String[] {"SDL2", "arcade"};
    }

    @Override
    protected SDLSurface createSDLSurface(Context context) {
        return new SDLSurface(context) {
            @Override
            public void surfaceChanged(SurfaceHolder holder, int format, int width, int height) {
                super.surfaceChanged(holder, format, width, height);
                applyFrameRate(holder.getSurface());
            }
        };
    }

    private void applyFrameRate(Surface surface) {
        if (Build.VERSION.SDK_INT >= 30 && surface.isValid()) {
            surface.setFrameRate(requestedFrameRate, Surface.FRAME_RATE_COMPATIBILITY_DEFAULT);
        }
    }

    // Called from the SDL thread. Surface operations stay on the UI thread.
    public int configureDisplayRate(int preferred) {
        if ((preferred == 60 || preferred == 120) && preferred != requestedFrameRate) {
            requestedFrameRate = preferred;
            runOnUiThread(() -> {
                if (mSurface != null) applyFrameRate(mSurface.getHolder().getSurface());
            });
        }
        Display display = getWindowManager().getDefaultDisplay();
        return Math.round(display.getRefreshRate());
    }

    @Override
    protected void onCreate(Bundle state) {
        boolean ready = false;
        try {
            unpack("arcade", getFilesDir().toPath());
            ready = true;
        } catch (IOException error) {
            Log.e(TAG, "Error al preparar los archivos de Arcade Kong.", error);
        }
        super.onCreate(state);
        if (!ready) {
            Toast.makeText(this, "No se pudieron abrir los recursos del juego.", Toast.LENGTH_LONG).show();
            finish();
        }
    }

    private void unpack(String source, Path destination) throws IOException {
        String[] entries = getAssets().list(source);
        if (entries == null || entries.length == 0) {
            throw new IOException("No se encontraron los recursos en " + source);
        }
        for (String entry : entries) {
            String path = source + "/" + entry;
            Path target = destination.resolve(entry);
            String[] children = getAssets().list(path);
            if (children != null && children.length > 0) {
                Files.createDirectories(target);
                unpack(path, target);
            } else {
                try (InputStream stream = getAssets().open(path)) {
                    replace(target, stream);
                }
            }
        }
    }

    private static void replace(Path target, InputStream stream) throws IOException {
        Path temp = Files.createTempFile(target.getParent(), ".arcade-", ".tmp");
        try {
            Files.copy(stream, temp, StandardCopyOption.REPLACE_EXISTING);
            Files.move(temp, target, StandardCopyOption.ATOMIC_MOVE, StandardCopyOption.REPLACE_EXISTING);
        } finally {
            Files.deleteIfExists(temp);
        }
    }

    // Called from the SDL thread when the player chooses Cargar ROM.
    private boolean romPickerEnglish;

    public void chooseRom(boolean english) {
        runOnUiThread(() -> {
            romPickerEnglish = english;
            Intent picker = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            picker.addCategory(Intent.CATEGORY_OPENABLE);
            picker.setType("*/*");
            try {
                startActivityForResult(picker, ROM_REQUEST);
            } catch (ActivityNotFoundException error) {
                Log.w(TAG, "Selector de archivos no disponible.", error);
                Toast.makeText(this, english ? "Could not open the file picker."
                        : "No se pudo abrir el selector de archivos.", Toast.LENGTH_LONG).show();
            }
        });
    }

    @Override
    protected void onActivityResult(int request, int result, Intent intent) {
        super.onActivityResult(request, result, intent);
        if (request != ROM_REQUEST || result != RESULT_OK || intent == null || intent.getData() == null) return;
        final boolean english = romPickerEnglish;
        Thread worker = new Thread(() -> {
            String notice;
            try (InputStream stream = getContentResolver().openInputStream(intent.getData())) {
                byte[] data = readRom(stream);
                if (data == null) {
                    notice = english ? "This ROM is not the supported revision."
                            : "La ROM no coincide con la revisión compatible.";
                } else {
                    try (InputStream rom = new ByteArrayInputStream(data)) {
                        replace(new File(getFilesDir(), "game.nes").toPath(), rom);
                    }
                    notice = english ? "ROM loaded. Choose 1 player or 2 players."
                            : "ROM cargada. Elige 1 jugador o 2 jugadores.";
                    Log.i(TAG, "ROM compatible importada.");
                }
            } catch (IOException | NoSuchAlgorithmException | SecurityException error) {
                Log.e(TAG, "No se pudo cargar la ROM.", error);
                notice = english ? "Could not open the selected file."
                        : "No se pudo abrir el archivo seleccionado.";
            }
            final String message = notice;
            runOnUiThread(() -> Toast.makeText(this, message, Toast.LENGTH_LONG).show());
        }, "rom-import");
        worker.start();
    }

    private static byte[] readRom(InputStream stream) throws IOException, NoSuchAlgorithmException {
        if (stream == null) return null;
        byte[] data = new byte[ROM_SIZE];
        int offset = 0;
        while (offset < data.length) {
            int count = stream.read(data, offset, data.length - offset);
            if (count <= 0) return null;
            offset += count;
        }
        if (stream.read() != -1 || data[0] != 'N' || data[1] != 'E' || data[2] != 'S'
                || data[3] != 0x1a || data[4] != 1 || data[5] != 1
                || (data[6] & 0xf4) != 0 || (data[7] & 0xf0) != 0) return null;
        MessageDigest sha256 = MessageDigest.getInstance("SHA-256");
        sha256.update(data, 16, data.length - 16);
        byte[] digest = sha256.digest();
        StringBuilder text = new StringBuilder(64);
        for (byte value : digest) {
            text.append(Character.forDigit((value & 255) >> 4, 16));
            text.append(Character.forDigit(value & 15, 16));
        }
        return ROM_HASH.contentEquals(text) ? data : null;
    }

    @Override
    public boolean dispatchTouchEvent(MotionEvent event) {
        return true;
    }

    @Override
    public void onBackPressed() {
        SDLActivity.onNativeKeyDown(KeyEvent.KEYCODE_ESCAPE);
        getWindow().getDecorView().postDelayed(
            () -> SDLActivity.onNativeKeyUp(KeyEvent.KEYCODE_ESCAPE), 100);
    }
}
