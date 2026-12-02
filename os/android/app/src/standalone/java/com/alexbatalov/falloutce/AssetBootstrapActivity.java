package com.alexbatalov.falloutce;
import android.app.Activity;
import android.os.Bundle;
import android.content.Intent;
import android.widget.TextView;
import android.graphics.Color;
/** Private/local modified CE build. No folder picker or network bootstrap. */
public class AssetBootstrapActivity extends Activity {
    private TextView text;
    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        text = new TextView(this); text.setTextSize(22); text.setTextColor(Color.WHITE);
        text.setBackgroundColor(Color.rgb(18,22,20)); text.setPadding(48,48,48,48);
        text.setText("Modified Fallout CE · private standalone prototype\nPreparing bundled resources…");
        setContentView(text);
        new Thread(() -> {
            try {
                new AssetInstaller(this, message -> runOnUiThread(() -> text.setText(message))).install();
                runOnUiThread(() -> { startActivity(new Intent(this, StandaloneActivity.class)); finish(); });
            } catch (Exception error) {
                android.util.Log.e("CEAssets", "BOOTSTRAP_FAILED", error);
                runOnUiThread(() -> text.setText("Resource verification failed. Existing saves were preserved.\n" + error.getMessage()));
            }
        }, "CEAssetInstaller").start();
    }
}
