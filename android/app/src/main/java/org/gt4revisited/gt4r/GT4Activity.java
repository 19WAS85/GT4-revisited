package org.gt4revisited.gt4r;

import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Intent;
import android.net.Uri;
import android.util.Log;

import org.gt3revisited.gt3r.GT3Activity;

import java.util.concurrent.atomic.AtomicReference;

/** GT4 Revisited's activity on the shared engine's SDL activity. */
public class GT4Activity extends GT3Activity {
    // Android can reclaim the game while Files is open. A fixed request code lets the new
    // activity accept the answer even when SDL's original dialog callback is gone.
    private static final int REQUEST_DISC = 0x6736;
    private final AtomicReference<String> discPick = new AtomicReference<>();

    /** Called on the game thread. ISO and CHD files can have no known MIME type. */
    public boolean pickDisc() {
        runOnUiThread(() -> {
            Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT)
                    .addCategory(Intent.CATEGORY_OPENABLE)
                    .setType("*/*")
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION);
            try {
                startActivityForResult(intent, REQUEST_DISC);
            } catch (ActivityNotFoundException | SecurityException e) {
                Log.w("GT4R", "Cannot open the disc picker", e);
                discPick.set("unavailable");
            }
        });
        return true;
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        if (requestCode != REQUEST_DISC) {
            super.onActivityResult(requestCode, resultCode, data);
            return;
        }
        if (resultCode == RESULT_CANCELED) {
            discPick.set("");
            return;
        }
        Uri uri = resultCode == RESULT_OK && data != null ? data.getData() : null;
        if (resultCode == RESULT_OK && data != null && uri == null) {
            ClipData clip = data.getClipData();
            if (clip != null && clip.getItemCount() == 1) uri = clip.getItemAt(0).getUri();
        }
        if (uri == null || !"content".equals(uri.getScheme())) {
            discPick.set("missing");
            return;
        }
        // GT3Activity keeps the read grant for the next launch, including for a ClipData result.
        super.onActivityResult(requestCode, resultCode, data.setData(uri));
        discPick.set(uri.toString());
    }

    /** Called at startup and while a pick is pending. Null means no answer, empty means canceled. */
    public String takeDiscPick() {
        return discPick.getAndSet(null);
    }

    @Override
    protected String joinLinkScheme() {
        return "gt4r";
    }

    @Override
    protected Class<?> deviceTestActivity() {
        return GT4DeviceTestActivity.class;
    }
}
