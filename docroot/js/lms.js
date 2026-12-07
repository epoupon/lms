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
	},

	setupScrollButtons(row, buttons) {
		const [prev, next] = buttons.querySelectorAll("button");
		const update = () => {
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
