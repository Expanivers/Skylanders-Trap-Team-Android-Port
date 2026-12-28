package org.wwhdrecomp.wwhd;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;

import java.io.File;

// The launcher icon: the setup on the first start (or while game files are missing), else the game.
public class StartActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        File files = getExternalFilesDir(null);
        // a running game keeps its settings in memory and would write over what the setup saves
        boolean setup = !WwhdActivity.running
            && (!GameFiles.missing(files).isEmpty() || !"1".equals(new Settings(files).get("setupDone", "0")));
        startActivity(new Intent(this, setup ? SetupActivity.class : WwhdActivity.class));
        finish();
    }
}
