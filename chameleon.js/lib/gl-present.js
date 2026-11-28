mergeInto(LibraryManager.library, {
  gl_present_yield: function () {
    return new Promise(function (resolve) {
      setTimeout(resolve, 0);
    });
  },
});
