package com.albumdisplay.app

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import com.albumdisplay.app.nav.AppNav
import com.albumdisplay.app.ui.theme.VinylTheme

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val graph = (application as AlbumApp).graph
        setContent {
            VinylTheme { AppNav(graph, onExit = ::finish) }
        }
    }
}
