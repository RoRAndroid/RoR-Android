package org.rorandroid.drive;

import android.app.NativeActivity;
import android.content.Intent;
import android.net.Uri;

public class MainActivity extends NativeActivity {
    public static final int REQ_SAF_TREE = 4201;

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (requestCode == REQ_SAF_TREE && resultCode == RESULT_OK && data != null) {
            Uri uri = data.getData();
            if (uri != null) {
                int flags = data.getFlags() & (Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_GRANT_WRITE_URI_PERMISSION);
                if (flags == 0) flags = Intent.FLAG_GRANT_READ_URI_PERMISSION;
                NetHelper.onSafTreePicked(this, uri, flags);
            }
        }
    }
}
