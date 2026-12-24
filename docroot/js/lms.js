// @license magnet:?xt=urn:btih:1f739d935676111cfff4b4693e3816e664797050&dn=gpl-3.0.txt GPL-v3-or-Later

const LMS = {
	onLoadCover(image) {
		image.classList.add("Lms-cover-loaded");
	},

	updateActiveNav(current) {
		const menuItems = document.querySelectorAll('.nav-item a[href]:not([href=""])');
		for (const menuItem of menuItems) {
			menuItem.classList.toggle("active", menuItem.getAttribute("href") === current);
		}
	},

	setupCollapsibleSearchField(root) {
		const button = root.querySelector("button");
		const field = root.querySelector("input");
		button.addEventListener("click", () => {
			button.hidden = true;
			field.hidden = false;
			field.focus();
		});
		field.addEventListener("blur", () => {
			if (field.value === "") {
				field.hidden = true;
				button.hidden = false;
			}
		});
		// Closes at once, like a find bar: keyup comes after the clearing on keydown
		field.addEventListener("keyup", (event) => {
			if (event.key === "Escape" && field.value === "") {
				field.blur();
			}
		});
	},

	// Searches once typing pauses, or at once on Enter and on leaving (before the click that left the field)
	// Escape clears, then leaves (for the player shortcuts)
	setupSearchField(field) {
		let timer = null;
		const search = () => {
			clearTimeout(timer);
			timer = null;
			Wt.emit(field, "textChanged");
		};
		const searchIfPending = () => {
			if (timer !== null) {
				search();
			}
		};
		field.addEventListener("input", () => {
			clearTimeout(timer);
			timer = setTimeout(search, 150);
		});
		field.addEventListener("blur", searchIfPending);
		// Back/Forward leave without a blur: a search coming after would undo them
		window.addEventListener("popstate", () => {
			clearTimeout(timer);
			timer = null;
		});
		field.addEventListener("keydown", (event) => {
			if (event.isComposing) {
				return;
			}
			if (event.key === "Enter") {
				searchIfPending();
			} else if (event.key === "Escape") {
				event.preventDefault(); // some browsers clear search fields themselves
				if (field.value !== "") {
					field.value = "";
					search();
				} else {
					field.blur();
				}
			}
		});
	},

	setupScrollButtons(row, buttons) {
		const [prev, next] = buttons.querySelectorAll("button");
		const update = () => {
			// Not d-none: the header must keep its height
			buttons.classList.toggle("invisible", row.scrollWidth <= row.clientWidth + 1);
			prev.disabled = row.scrollLeft <= 0;
			next.disabled = row.scrollLeft + row.clientWidth >= row.scrollWidth - 1;
		};
		prev.addEventListener("click", () => row.scrollBy({ left: -row.clientWidth, behavior: "smooth" }));
		next.addEventListener("click", () => row.scrollBy({ left: row.clientWidth, behavior: "smooth" }));
		row.addEventListener("scroll", update);
		new ResizeObserver(update).observe(row);
		new MutationObserver(() => {
			row.scrollLeft = 0;
			update();
		}).observe(row, { childList: true });
		update();
	},
};

// @license-end
