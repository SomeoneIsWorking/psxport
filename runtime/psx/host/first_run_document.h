// first_run_document.h — the first-run screen's markup: setup-ui's plain page in the middle, over the title's faint picture
// (setup-ui docs/design.md "A document of its own"; its stylesheet stays setup-ui's). A picture given as Design::picture
// would bring the dressed layout, with the words beside it.
#pragma once

namespace psx::host {

inline constexpr const char *kFirstRunDocument = R"rml(<rml>
<head>
	<link type="text/rcss" href="setup.rcss"/>
</head>
<body>
	<div style="position: absolute; top: 0; right: 0; bottom: 0; left: 0; decorator: image(picture.png cover 30% 50%);"></div>
	<div id="screen">
		<div id="scroller">
			<div id="column">
				<h1 id="title"></h1>
				<p id="message"></p>
				<p id="status"></p>
				<div id="rows"></div>
				<div id="copy">
					<div id="progress"><div id="progress-fill"></div></div>
					<div id="progress-words">
						<p id="progress-text"></p>
						<p id="progress-share"></p>
					</div>
				</div>
				<div id="actions">
					<button id="start" class="main">Start</button>
					<button id="browse" class="main"></button>
					<button id="second" class="other"></button>
					<button id="again" class="other"></button>
					<button id="details-toggle" class="other"></button>
					<button id="cancel" class="other"></button>
				</div>
				<p id="hint"></p>
				<div id="data">
					<p id="data-place"></p>
					<button id="data-change" class="other"></button>
				</div>
				<p id="footer"></p>
			</div>
		</div>
	</div>
	<div id="picker">
		<h1 id="picker-title"></h1>
		<p id="picker-path"></p>
		<div id="picker-rows"></div>
		<p id="picker-count"></p>
		<div id="picker-buttons"></div>
	</div>
</body>
</rml>)rml";

} // namespace psx::host
