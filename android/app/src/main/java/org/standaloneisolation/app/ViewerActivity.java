package org.standaloneisolation.app;

import android.util.Log;

import org.libsdl.app.SDLActivity;

import java.io.File;

/** Hosts the viewer (libmain.so, SDL linked into it). Its options: args.txt in the app's files (docs/QUEST.md). */
public class ViewerActivity extends SDLActivity {
    @Override
    protected String[] getLibraries() {
        return new String[] { "main" };
    }

    // A headset's activity has no system bars to hide; SDL would wait for a new size that never comes.
    @Override
    protected boolean sendCommand(int command, Object data) {
        if (command == COMMAND_CHANGE_WINDOW_STYLE) return true;
        return super.sendCommand(command, data);
    }

    // SDL's main cannot run twice in a process: the process ends with it.
    @Override
    public void finish() {
        if (mSDLMainFinished) finishAndRemoveTask();
        else super.finish();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        if (mSDLMainFinished) android.os.Process.killProcess(android.os.Process.myPid());
    }

    @Override
    protected void main() { // (a thread of its own)
        try {
            Bundle.unpack(new File(getPackageCodePath()), getFilesDir(), getExternalFilesDir(null));
        } catch (Exception e) {
            Log.e("standalone-isolation", "the game in this app could not be unpacked", e);
            finish();
            return;
        }
        super.main();
        if (isFinishing() || isDestroyed()) android.os.Process.killProcess(android.os.Process.myPid());
    }
}
