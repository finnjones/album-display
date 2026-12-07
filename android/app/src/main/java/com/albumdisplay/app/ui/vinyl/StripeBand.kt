package com.albumdisplay.app.ui.vinyl

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.unit.dp
import com.albumdisplay.app.ui.theme.LocalVinyl

/** The three-stripe 70s band: decorative orange, mustard, brown. */
@Composable
fun StripeBand(modifier: Modifier = Modifier) {
    val v = LocalVinyl.current
    Column(modifier.fillMaxWidth()) {
        for (c in listOf(v.decorativeOrange, v.mustard, v.brownStripe)) {
            Column(Modifier.fillMaxWidth().height(5.dp).background(c)) {}
        }
    }
}
