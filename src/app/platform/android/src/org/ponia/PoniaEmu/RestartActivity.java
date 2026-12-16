// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Equuleus Works

package org.ponia.PoniaEmu;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;

import java.io.File;


// Restarts the app (see MainActivity.restartApp). Runs in its own process with a transparent window: it is opened while the
// app is still in front, waits until the old process has ended, opens MainActivity in a new process and ends itself.
public class RestartActivity extends Activity {
    static final String EXTRA_PID = "org.ponia.PoniaEmu.restart_pid";
    private static final int POLL_MS = 100;
    private static final int MAX_WAIT_MS = 5000;

    private int m_waited = 0;

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        final int pid = getIntent().getIntExtra(EXTRA_PID, -1);
        final Handler handler = new Handler(Looper.getMainLooper());
        handler.post(new Runnable() {
            @Override
            public void run() {
                // /proc/<pid> disappears when the old process has ended
                if (pid > 0 && new File("/proc/" + pid).exists() && m_waited < MAX_WAIT_MS) {
                    m_waited += POLL_MS;
                    handler.postDelayed(this, POLL_MS);
                    return;
                }
                final Intent i = new Intent(RestartActivity.this, MainActivity.class);
                i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
                startActivity(i);
                finish();
                android.os.Process.killProcess(android.os.Process.myPid());
            }
        });
    }
}
